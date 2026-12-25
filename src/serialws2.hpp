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
#ifndef SRC_SERIALWS2_HPP_
#define SRC_SERIALWS2_HPP_

#ifndef ESPFWK_DISABLE_WEBSERVER

#ifdef ESPFWK_PSYCHIC_HTTP

#include <Print.h>
#include <PsychicHttp.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <espframework.hpp>
#include <functional>
#include <vector>

/**
 * Sends the log to the web page (/serialws). The log is only for logged in
 * users, a browser cannot set the Authorization header on a websocket so the
 * first message from the client must be the token from /api/auth. A client
 * gets no data before that and is disconnected if the token is wrong.
 */
class SerialWebSocket : public Print {
 public:
  using TokenValidator = std::function<bool(const String &token)>;

 protected:
  PsychicHttpServer *_server = 0;
  PsychicWebSocketHandler *_webSocket = 0;
  Print *_secondayLog = 0;
  uint8_t _buf[40] = {0};
  uint32_t _bufSize = 0;
  TokenValidator _validator;
  std::vector<int> _loggedIn;  // Sockets that have sent a valid token
  SemaphoreHandle_t _mutex = nullptr;  // Guards _buf/_bufSize/_loggedIn against
                                       // concurrent access from other tasks.
                                       // Never log while holding it, the log
                                       // ends up in write().

  void lock() {
    if (_mutex) xSemaphoreTake(_mutex, portMAX_DELAY);
  }
  void unlock() {
    if (_mutex) xSemaphoreGive(_mutex);
  }
  bool isLoggedIn(int socket);
  esp_err_t handleFrame(PsychicWebSocketRequest *request,
                        httpd_ws_frame_t *frame);

 public:
  SerialWebSocket() {}
  // Without a validator no client can log in, the log then only goes to the
  // secondary output.
  void begin(PsychicHttpServer *_server, Print *secondary = 0,
             TokenValidator validator = nullptr);
  // Disconnects all clients, they have to send a new token
  void logout();
  size_t write(uint8_t c);
  using Print::write;
  void flush();
  void loop() {}
};

#endif  // ESPFWK_PSYCHIC_HTTP

#endif  // ESPFWK_DISABLE_WEBSERVER

#endif  // SRC_SERIALWS2_HPP_

// EOF
