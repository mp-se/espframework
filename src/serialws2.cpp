/*
  Copyright (c) 2021-2026 Magnus
  https://github.com/mp-se/espframework

  This program is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program. If not, see <https://www.gnu.org/licenses/>.
*/
#ifndef ESPFWK_DISABLE_WEBSERVER

#ifdef ESPFWK_PSYCHIC_HTTP

#include <algorithm>
#include <log.hpp>
#include <serialws2.hpp>

void SerialWebSocket::begin(PsychicHttpServer *server, Print *secondary,
                            TokenValidator validator) {
  if (!_mutex) _mutex = xSemaphoreCreateMutex();

  Log.notice(F("WS  : Starting serial websocket" CR));
  _server = server;
  _secondayLog = getLogOutput(secondary);
  _validator = validator;
  _webSocket = new PsychicWebSocketHandler();
  _webSocket->onFrame(
      [this](PsychicWebSocketRequest *request, httpd_ws_frame_t *frame) {
        return handleFrame(request, frame);
      });
  _webSocket->onClose([this](PsychicWebSocketClient *client) {
    // The socket number is reused by the next client, it must be forgotten
    lock();
    _loggedIn.erase(
        std::remove(_loggedIn.begin(), _loggedIn.end(), client->socket()),
        _loggedIn.end());
    unlock();
  });
  _server->on("/serialws", _webSocket);
}

bool SerialWebSocket::isLoggedIn(int socket) {
  lock();
  bool found = std::find(_loggedIn.begin(), _loggedIn.end(), socket) !=
               _loggedIn.end();
  unlock();
  return found;
}

esp_err_t SerialWebSocket::handleFrame(PsychicWebSocketRequest *request,
                                       httpd_ws_frame_t *frame) {
  int socket = request->client()->socket();

  // Nothing but the token is expected from the client
  if (isLoggedIn(socket)) return ESP_OK;

  String token;
  if (frame->payload && frame->len)
    token = String(reinterpret_cast<const char *>(frame->payload), frame->len);

  if (!_validator || !_validator(token)) {
    Log.warning(F("WS  : Invalid token, closing serial websocket." CR));
    request->client()->close();
    return ESP_OK;
  }

  lock();
  _loggedIn.push_back(socket);
  unlock();
  Log.notice(F("WS  : Client logged in to serial websocket." CR));
  return ESP_OK;
}

void SerialWebSocket::logout() {
  lock();
  std::vector<int> sockets;
  sockets.swap(_loggedIn);
  unlock();

  for (int socket : sockets) httpd_sess_trigger_close(_server->server, socket);
}

size_t SerialWebSocket::write(uint8_t c) {
  // _buf/_bufSize are shared state: write() can be called concurrently from
  // any task that logs (e.g. the Arduino loop task and application background
  // tasks), so guard every access with a mutex.
  lock();

  // Flush before writing if the buffer is already full, so we never index
  // past the end of _buf.
  if (_bufSize >= (sizeof(_buf) - 1)) flush();

  _buf[_bufSize++] = c;

  if (_bufSize >= (sizeof(_buf) - 1) || c == '\n') {
    flush();
  }

  unlock();

  return sizeof(c);
}

void SerialWebSocket::flush() {
  if (_secondayLog) _secondayLog->write(_buf, _bufSize);

  // Called with the mutex held. The data is copied and sent by the web server
  // task.
  for (int socket : _loggedIn) {
    PsychicClient client(_server->server, socket);
    PsychicWebSocketClient(&client).sendMessage(HTTPD_WS_TYPE_TEXT, _buf,
                                                _bufSize);
  }

  memset(_buf, 0, sizeof(_buf));
  _bufSize = 0;
}

#endif  // ESPFWK_PSYCHIC_HTTP

#endif  // ESPFWK_DISABLE_WEBSERVER

// EOF
