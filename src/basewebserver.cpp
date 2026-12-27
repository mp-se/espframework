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

#ifndef ESPFWK_PSYCHIC_HTTP

#include <baseconfig.hpp>
#include <basewebserver.hpp>
#include <espframework.hpp>
#include <firmware_check.hpp>
#include <looptimer.hpp>

#ifdef ESP8266
#undef MAX_SKETCH_SPACE
#define MAX_SKETCH_SPACE 1044464
#else
#include <HTTPUpdate.h>
#ifndef MAX_SKETCH_SPACE
#define MAX_SKETCH_SPACE 0x1c0000
#warning "MAX_SKETCH_SPACE is not defined, using default value of 0x1c0000"
#endif
#endif

#ifdef ESP8266
#define INCBIN_OUTPUT_SECTION ".irom.text"
#include <incbin.hpp>
// These are used in the webhandler class and needs to be defined when using
// ESP8266. For esp32 the files are defined in the platformio.ini file
INCBIN(IndexHtml, "html/index.html");
INCBIN(AppJs, "html/app.js.gz");
INCBIN(AppCss, "html/app.css.gz");
INCBIN(FaviconIco, "html/favicon.ico.gz");
#endif

static bool isSafeLanguageFilePath(const String& path) {
  return path.length() > 0 && path.length() <= 96 && path.startsWith("/") &&
         path.indexOf("..") == -1 && path.indexOf('\\') == -1 &&
         (path.endsWith(".json") || path.endsWith(".json.gz"));
}

BaseWebServer::BaseWebServer(WebConfigInterface *config) {
  _webConfig = config;
}

bool BaseWebServer::isAuthenticated(AsyncWebServerRequest *request) {
  resetWifiPortalTimer();

  if (request->hasHeader("Authorization")) {
    String token("Bearer ");
    token += _webConfig->getID();

    if (request->getHeader("Authorization")->value() == token) {
      return true;
    }
  }

  Log.info(F("WEB : No valid authorization header found, returning error 401. "
             "Url %s" CR),
           request->url().c_str());
  AsyncWebServerResponse *response = request->beginResponse(401);
  request->send(response);
  return false;
}

void BaseWebServer::loop() {
  if (!_server) return;

#ifdef ESP8266
  MDNS.update();
#endif

  if (_wifiSetup) {
    if (LoopTimer::hasElapsed(
            _wifiPortalTimer,
            static_cast<uint32_t>(_webConfig->getWifiPortalTimeout()) * 1000U)) {
      Log.notice(F("WEB : Wifi portal timeout, reboot device." CR));
      delay(500);
      ESP_RESET();
    }
  }

  if (_rebootTask) {
    if (LoopTimer::hasElapsed(_rebootTimer, 1000U)) {
      Log.notice(F("WEB : Rebooting..." CR));
      delay(500);
      ESP_RESET();
    }
  }

  if (_wifiScanTask) {
    JsonDocument doc;

    doc[PARAM_STATUS] = false;
    doc[PARAM_SUCCESS] = true;
    doc[PARAM_MESSAGE] = "";

    JsonArray networks = doc[PARAM_NETWORKS].to<JsonArray>();

    Log.notice(F("WEB : Scanning for wifi networks." CR));
    int noNetwork = WiFi.scanNetworks(false, false);

    for (int i = 0; i < noNetwork; i++) {
      networks[i][PARAM_SSID] = WiFi.SSID(i);
      networks[i][PARAM_RSSI] = WiFi.RSSI(i);
      networks[i][PARAM_CHANNEL] = WiFi.channel(i);
#ifdef ESP8266
      networks[i][PARAM_ENCRYPTION] = WiFi.encryptionType(i);
#else
      networks[i][PARAM_ENCRYPTION] = WiFi.encryptionType(i);
#endif
    }

    unsigned int ret = serializeJson(doc, _wifiScanData);
    Log.notice(F("WEB : Scan complete %d, %s." CR), ret, _wifiScanData.c_str());
    _wifiScanTask = false;
  }
}

void BaseWebServer::webHandleUploadFirmware(AsyncWebServerRequest *request,
                                            String filename, size_t index,
                                            uint8_t *data, size_t len,
                                            bool final) {
  if (!isAuthenticated(request)) {
    return;
  }

  uint32_t maxSketchSpace = MAX_SKETCH_SPACE;
  Log.verbose(F("WEB : BaseWebHandler callback for /api/firmware." CR));

  if (!index) {
    _uploadedSize = 0;
    _uploadReturn = 500;

    String error;
    if (!validateFirmwareImage(data, len, error)) {
      _uploadReturn = 400;
      Log.error(F("WEB : Rejected firmware upload: %s." CR), error.c_str());
      return;
    }

#ifdef ESP8266
    Update.runAsync(true);
#endif
    if (!Update.begin(request->contentLength(), U_FLASH, LED_BUILTIN)) {
      _uploadReturn = 500;
      Log.error(F("WEB : Not enough space to store for this firmware (%d)." CR),
                request->contentLength());
      return;
    } else {
      _uploadReturn = 200;
      Log.notice(F("WEB : Start firmware upload, max sketch size %d kb, size "
                   "%d kb." CR),
                 maxSketchSpace / 1024, request->contentLength() / 1024);
    }
  }

  if (_uploadReturn != 200) return;

  _uploadedSize += len;

  if (_uploadedSize > maxSketchSpace) {
    _uploadReturn = 500;
    Log.error(F("WEB : Firmware file is to large." CR));
#ifdef ESP8266
    Update.end();  // Clears the active updater after a failed upload.
#else
    Update.abort();
#endif
    return;
  } else if (Update.write(data, len) != len) {
    _uploadReturn = 500;
    Log.notice(F("WEB : Writing firmware upload %d (%d)." CR), len,
               maxSketchSpace);
#ifdef ESP8266
    Update.end();  // Clears the active updater after a failed upload.
#else
    Update.abort();
#endif
    return;
  } else {
    EspSerial.print(".");
  }

  if (final) {
    EspSerial.print("\n");
    Log.notice(F("WEB : Finished firmware upload." CR));
    if (Update.end(true)) {
      // Calling reset here will not wait for all the data to be sent, lets wait
      // a second before rebooting in loop.
      Log.notice(F("WEB : Scheduling reboot." CR));
      _rebootTimer = millis();
      _rebootTask = true;
    } else {
      Log.error(F("WEB : Failed to finish firmware flashing, error %d" CR),
                Update.getError());
      _uploadReturn = 500;
    }
  }
}

void BaseWebServer::webHandleUploadFile(AsyncWebServerRequest *request,
                                        String filename, size_t index,
                                        uint8_t *data, size_t len, bool final) {
  if (!isAuthenticated(request)) {
    return;
  }

#ifdef ESP8266
  FSInfo info;
  LittleFS.info(info);
  uint32_t freeBytes = info.totalBytes > info.usedBytes
                           ? info.totalBytes - info.usedBytes
                           : 0;
  uint32_t maxFileSize = freeBytes > 4096 ? freeBytes - 4096 : 0;
#else
  uint32_t freeBytes = LittleFS.totalBytes() > LittleFS.usedBytes()
                           ? LittleFS.totalBytes() - LittleFS.usedBytes()
                           : 0;
  uint32_t maxFileSize = freeBytes > 4096 ? freeBytes - 4096 : 0;
#endif
  Log.verbose(
      F("WEB : BaseWebHandler callback for /api/filesystem/upload." CR));

  if (!index) {
    _uploadReturn = 500;
    Log.notice(F("WEB : Start file upload, free space %d kb, size %d." CR),
               maxFileSize / 1024, request->contentLength());

    if (request->contentLength() > maxFileSize) {
      Log.error(F("WEB : File is to large to fit in file system." CR));
      _uploadReturn = 500;
      return;
    }

    request->_tempFile = LittleFS.open("/" + filename, "w");
    if (!request->_tempFile) {
      Log.error(F("WEB : Failed to create file for upload: %s." CR),
                filename.c_str());
      _uploadReturn = 500;
      return;
    }
    _uploadReturn = 200;
  }

  if (_uploadReturn != 200) return;

  if (len) {
    if (request->_tempFile.write(data, len) != len) {
      Log.error(F("WEB : Failed writing file data, requested %d bytes." CR),
                len);
      request->_tempFile.close();
      LittleFS.remove("/" + filename);
      _uploadReturn = 500;
      return;
    }
    EspSerial.print(".");
  }

  if (final) {
    Log.notice(F("WEB : Finished file upload." CR));
    request->_tempFile.close();
  }
}

void BaseWebServer::webHandlePageNotFound(
    AsyncWebServerRequest *request) const {
  if (_wifiSetup) {
    request->redirect("http://192.168.4.1");
    return;
  }

  if (request->method() == HTTP_OPTIONS) {
#if LOG_LEVEL == 6
    Log.verbose(F("WEB : Got OPTIONS request for %s." CR),
                request->url().c_str());
#endif
    if (_webConfig->isCorsAllowed()) {
      AsyncWebServerResponse *resp = request->beginResponse(200);
      resp->addHeader("Access-Control-Allow-Credentials", "true");
      resp->addHeader("Access-Control-Allow-Methods",
                      "GET,HEAD,OPTIONS,POST,PUT");
      resp->addHeader(
          "Access-Control-Allow-Headers",
          "Access-Control-Allow-Headers, Origin,Accept, X-Requested-With, "
          "Content-Type, Access-Control-Request-Method, "
          "Access-Control-Request-Headers, Authorization");
      request->send(resp);
      return;
    } else {
      Log.error(
          F("WEB : CORS is not enabled in configuration, ignoring OPTIONS "
            "request." CR));
    }
  }

  if (request->method() == HTTP_GET)
    Log.warning(F("WEB : GET on %s not recognized." CR),
                request->url().c_str());
  else if (request->method() == HTTP_POST)
    Log.warning(F("WEB : POST on %s not recognized." CR),
                request->url().c_str());
  else if (request->method() == HTTP_PUT)
    Log.warning(F("WEB : PUT on %s not recognized." CR),
                request->url().c_str());
  else if (request->method() == HTTP_DELETE)
    Log.warning(F("WEB : DELETE on %s not recognized." CR),
                request->url().c_str());
  else
    Log.warning(F("WEB : Unknown on %s not recognized." CR),
                request->url().c_str());

  request->redirect("/");
}

void BaseWebServer::webHandleAuth(AsyncWebServerRequest *request) const {
  Log.notice(F("WEB : webServer callback for /api/auth." CR));
  AsyncJsonResponse *response = new AsyncJsonResponse(false);
  JsonObject obj = response->getRoot().as<JsonObject>();
  obj[PARAM_TOKEN] = _webConfig->getID();
  response->setLength();
  request->send(response);
}

void BaseWebServer::webHandleFileSystem(AsyncWebServerRequest *request,
                                        JsonVariant &json) {
  if (!isAuthenticated(request)) {
    return;
  }

  Log.notice(F("WEB : webServer callback for /api/filesystem." CR));
  JsonObject obj = json.as<JsonObject>();

  if (!obj[PARAM_COMMAND].isNull()) {
    if (obj[PARAM_COMMAND] == String("dir")) {
      Log.notice(F("WEB : File system listing requested." CR));
      AsyncJsonResponse *response = new AsyncJsonResponse(false);
      JsonObject obj = response->getRoot().as<JsonObject>();

#ifdef ESP8266
      FSInfo info;
      LittleFS.info(info);

      obj[PARAM_TOTAL] = info.totalBytes;
      obj[PARAM_USED] = info.usedBytes;
      obj[PARAM_FREE] = info.totalBytes - info.usedBytes;

      Dir dir = LittleFS.openDir("/");
      int i = 0;
      JsonArray arr = obj[PARAM_FILES].to<JsonArray>();

      while (dir.next()) {
        arr[i][PARAM_FILE] = "/" + String(dir.fileName());
        arr[i][PARAM_SIZE] = static_cast<int>(dir.fileSize());
        i++;
      }
#else  // ESP32
      obj[PARAM_TOTAL] = LittleFS.totalBytes();
      obj[PARAM_USED] = LittleFS.usedBytes();
      obj[PARAM_FREE] = LittleFS.totalBytes() - LittleFS.usedBytes();

      File root = LittleFS.open("/");
      File f = root.openNextFile();
      int i = 0;

      JsonArray arr = obj[PARAM_FILES].to<JsonArray>();
      while (f) {
        arr[i][PARAM_FILE] = "/" + String(f.name());
        arr[i][PARAM_SIZE] = static_cast<int>(f.size());
        f = root.openNextFile();
        i++;
      }
      f.close();
      root.close();
#endif
      response->setLength();
      request->send(response);
    } else if (obj[PARAM_COMMAND] == String("del")) {
      Log.notice(F("WEB : File system delete requested." CR));

      if (!obj[PARAM_FILE].isNull()) {
        String f = obj[PARAM_FILE];
        LittleFS.remove(f);
        request->send(200);
      } else {
        request->send(400);
      }
    } else if (obj[PARAM_COMMAND] == String("get")) {
      Log.notice(F("WEB : File system get requested." CR));
      if (!obj[PARAM_FILE].isNull()) {
        String f = obj[PARAM_FILE];

        if (LittleFS.exists(obj[PARAM_FILE].as<String>())) {
          AsyncWebServerResponse *response =
              request->beginResponse(LittleFS, f, "");
          request->send(response);
        } else {
          request->send(404);
        }
      } else {
        request->send(400);
      }
    } else {
      Log.warning(F("WEB : Unknown file system command." CR));
      request->send(400);
    }
  } else {
    Log.warning(F("WEB : Unknown file system command." CR));
    request->send(400);
  }
}

void BaseWebServer::webHandleWifiScan(AsyncWebServerRequest *request) {
  if (!isAuthenticated(request)) {
    return;
  }

  Log.notice(F("WEB : webServer callback for /api/wifi/scan." CR));
  _wifiScanTask = true;
  _wifiScanData = "";
  AsyncJsonResponse *response = new AsyncJsonResponse(false);
  JsonObject obj = response->getRoot().as<JsonObject>();
  obj[PARAM_SUCCESS] = true;
  obj[PARAM_MESSAGE] = "Scheduled wifi scanning";
  obj[PARAM_MESSAGE_CODE] = ESPFWK_WEB_ERR("WIFI_SCAN_SCHEDULED");
  response->setLength();
  request->send(response);
}

void BaseWebServer::webHandleWifiScanStatus(AsyncWebServerRequest *request) {
  if (!isAuthenticated(request)) {
    return;
  }

#if LOG_LEVEL == 6
  Log.verbose(F("WEB : webServer callback for /api/wifi/scan/status." CR));
#endif

  if (_wifiScanTask || !_wifiScanData.length()) {
    AsyncJsonResponse *response = new AsyncJsonResponse(false);
    JsonObject obj = response->getRoot().as<JsonObject>();
    obj[PARAM_STATUS] = static_cast<bool>(_wifiScanTask);
    obj[PARAM_SUCCESS] = false;
    obj[PARAM_MESSAGE] =
        _wifiScanTask ? "Wifi scanning running" : "No scanning running";
    obj[PARAM_MESSAGE_CODE] =
        _wifiScanTask ? ESPFWK_WEB_ERR("WIFI_SCAN_RUNNING") : ESPFWK_WEB_ERR("WIFI_SCAN_NOT_RUNNING");
        
    response->setLength();
    request->send(response);
  } else {
    request->send(200, "application/json", _wifiScanData);
  }
}

void BaseWebServer::webHandleRestart(AsyncWebServerRequest *request) {
  if (!isAuthenticated(request)) {
    return;
  }

  Log.notice(F("WEB : webServer callback for /api/restart." CR));
  AsyncJsonResponse *response = new AsyncJsonResponse(false);
  JsonObject obj = response->getRoot().as<JsonObject>();
  obj[PARAM_STATUS] = true;
  obj[PARAM_SUCCESS] = true;
  obj[PARAM_MESSAGE] = "Restarting...";
  obj[PARAM_MESSAGE_CODE] = ESPFWK_WEB_ERR("RESTARTING");
  response->setLength();
  request->send(response);
  _rebootTimer = millis();
  _rebootTask = true;
}

void BaseWebServer::webHandlePing(AsyncWebServerRequest *request) const {
#if LOG_LEVEL == 6
  Log.verbose(F("WEB : webServer callback for /api/ping." CR));
#endif
  AsyncJsonResponse *response = new AsyncJsonResponse(false);
  JsonObject obj = response->getRoot().as<JsonObject>();
  obj[PARAM_STATUS] = true;
  response->setLength();
  request->send(response);
}

void BaseWebServer::webHandleLanguageFileDownload(AsyncWebServerRequest *request) {
  if (!isAuthenticated(request)) {
    return;
  }

  if (!request->hasParam("file")) {
    request->send(400);
    return;
  }

  String file = request->getParam("file")->value();
  if (!file.startsWith("/")) {
    file = "/" + file;
  }

  if (!isSafeLanguageFilePath(file)) {
    Log.warning(F("WEB : Invalid language file path." CR));
    request->send(400);
    return;
  }

  Log.notice(F("WEB : File download requested for %s." CR), file.c_str());

  if (!LittleFS.exists(file)) {
    Log.warning(F("WEB : File %s does not exist, returning 404." CR),
                file.c_str());
    request->send(404);
    return;
  }

  File f = LittleFS.open(file, "r");
  size_t fileSize = f.size();
  f.close();
  Log.notice(F("WEB : Sending file %s, size %d bytes, free heap %d." CR),
             file.c_str(), fileSize, ESP.getFreeHeap());

  request->send(LittleFS, file, "application/octet-stream");
}

void BaseWebServer::setupWebHandlers() {
  if (!_server) return;

  Log.notice(F("WEB : Setting up async web handlers." CR));
  _server->on("/", std::bind(&BaseWebServer::webReturnIndexHtml, this,
                             std::placeholders::_1));
  _server->on("/index.html", std::bind(&BaseWebServer::webReturnIndexHtml, this,
                                       std::placeholders::_1));
  _server->on("/js/app.js", std::bind(&BaseWebServer::webReturnAppJs, this,
                                      std::placeholders::_1));
  _server->on("/css/app.css", std::bind(&BaseWebServer::webReturnAppCss, this,
                                        std::placeholders::_1));
  _server->on("/favicon.ico", std::bind(&BaseWebServer::webReturnFavicon, this,
                                        std::placeholders::_1));

  AsyncCallbackJsonWebHandler *handler;

  _server->on("/api/auth", HTTP_GET, [this](AsyncWebServerRequest *request) {
    this->webHandleAuth(request);
  });
  _server->on("/api/wifi/status", HTTP_GET,
              [this](AsyncWebServerRequest *request) {
                this->webHandleWifiScanStatus(request);
              });
  _server->on("/api/wifi", HTTP_GET, [this](AsyncWebServerRequest *request) {
    this->webHandleWifiScan(request);
  });
  _server->on("/api/restart", HTTP_GET, [this](AsyncWebServerRequest *request) {
    this->webHandleRestart(request);
  });
  _server->on("/api/ping", HTTP_GET, [this](AsyncWebServerRequest *request) {
    this->webHandlePing(request);
  });
  _server->on(
      "/api/filesystem/upload", HTTP_POST,
      std::bind(&BaseWebServer::webReturnOK, this, std::placeholders::_1),
      std::bind(&BaseWebServer::webHandleUploadFile, this,
                std::placeholders::_1, std::placeholders::_2,
                std::placeholders::_3, std::placeholders::_4,
                std::placeholders::_5, std::placeholders::_6));
  handler = new AsyncCallbackJsonWebHandler(
      "/api/filesystem",
      std::bind(&BaseWebServer::webHandleFileSystem, this,
                std::placeholders::_1, std::placeholders::_2));
  _server->addHandler(handler);
  _server->on(
      "/api/firmware", HTTP_POST,
      std::bind(&BaseWebServer::webReturnOK, this, std::placeholders::_1),
      std::bind(&BaseWebServer::webHandleUploadFirmware, this,
                std::placeholders::_1, std::placeholders::_2,
                std::placeholders::_3, std::placeholders::_4,
                std::placeholders::_5, std::placeholders::_6));
  _server->on("/api/language", (WebRequestMethodComposite)HTTP_GET,
              [this](AsyncWebServerRequest *request) {
                webHandleLanguageFileDownload(request);
              });
  _server->onNotFound(std::bind(&BaseWebServer::webHandlePageNotFound, this,
                                std::placeholders::_1));
}

bool BaseWebServer::setupWebServer() {
  Log.notice(F("WEB : Configuring web server." CR));

  _server.reset(new AsyncWebServer(80));

  MDNS.begin(_webConfig->getMDNS());
  MDNS.addService("http", "tcp", 80);
  MDNS.addServiceTxt("http", "tcp", "ver", CFG_APPVER);
  MDNS.addServiceTxt("http", "tcp", "app", CFG_APPNAME);
  MDNS.addServiceTxt("http", "tcp", "id", _webConfig->getID());

#ifdef ESP8266
  FSInfo fs;
  LittleFS.info(fs);
  Log.notice(F("WEB : File system Total=%d, Used=%d." CR), fs.totalBytes,
             fs.usedBytes);
  Dir dir = LittleFS.openDir("/");
  while (dir.next()) {
    Log.notice(F("WEB : File=%s, %d bytes" CR), dir.fileName().c_str(),
               dir.fileSize());
    if (!dir.fileSize()) {
      Log.notice(F("WEB : Empty file detected, removing file." CR));
      LittleFS.remove(dir.fileName().c_str());
    }
  }
#else
  File root = LittleFS.open("/");
  File f = root.openNextFile();
  while (f) {
    Log.notice(F("WEB : File=%s, %d bytes" CR), f.name(), f.size());
    if (!f.size()) {
      Log.notice(F("WEB : Empty file detected, removing file." CR));
      String path = f.path();
      f.close();
      LittleFS.remove(path);
    }

    f = root.openNextFile();
  }
  f.close();
  root.close();
#endif

  setupWebHandlers();
  if (_webConfig->isCorsAllowed()) {
    DefaultHeaders::Instance().addHeader("Access-Control-Allow-Origin", "*");
  }

  _server->begin();
  Log.notice(F("WEB : Web server started." CR));
  return true;
}

#endif  // !ESPFWK_PSYCHIC_HTTP

#endif  // !ESPFWK_DISABLE_WEBSERVER

// EOF
