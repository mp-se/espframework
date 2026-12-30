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

#include <HTTPUpdate.h>
#include <base64.h>

#include <baseconfig.hpp>
#include <basewebserver2.hpp>
#include <espframework.hpp>
#include <firmware_check.hpp>
#include <looptimer.hpp>
#include <updatesign.hpp>
#if !defined(MAX_SKETCH_SPACE)
#define MAX_SKETCH_SPACE 0x1c0000
#warning "MAX_SKETCH_SPACE is not defined, using default value of 0x1c0000"
#endif

#if defined(ESPFWK_SETUP_HTTPS)
// Length limits for the admin password, the wifi/https login is not meant for
// short passwords. 64 is the longest that fits the basic auth handling.
#if !defined(ESPFWK_ADMIN_PASS_MIN_LENGTH)
#define ESPFWK_ADMIN_PASS_MIN_LENGTH 8
#endif
#define ESPFWK_ADMIN_PASS_MAX_LENGTH 64
#endif

// Failed logins in a row before the login is locked, and for how long (seconds)
#if !defined(ESPFWK_LOGIN_MAX_FAILURES)
#define ESPFWK_LOGIN_MAX_FAILURES 5
#endif
#if !defined(ESPFWK_LOGIN_LOCK_TIME)
#define ESPFWK_LOGIN_LOCK_TIME 30
#endif

static bool isSafeLanguageFilePath(const String& path) {
  return path.length() > 0 && path.length() <= 96 && path.startsWith("/") &&
         path.indexOf("..") == -1 && path.indexOf('\\') == -1 &&
         (path.endsWith(".json") || path.endsWith(".json.gz"));
}

BaseWebServer::BaseWebServer(WebConfigInterface *config) {
  _webConfig = config;
}

#if defined(ESPFWK_SETUP_HTTPS)
void BaseWebServer::sendNotClaimed(PsychicRequest *request) {
  PsychicResponse response(request);
  Log.warning(F("WEB : No admin password set, refusing %s." CR),
              request->url().c_str());
  response.send(403, "application/json", "{\"claimed\":false}");
}
#endif

bool BaseWebServer::isAuthenticated(PsychicRequest *request) {
#if defined(ESPFWK_SETUP_HTTPS)
  if (isSslEnabled() && !isClaimed()) {
    sendNotClaimed(request);
    return false;
  }
#endif

  if (request->hasHeader("Authorization")) {
    String authHeader = request->header("Authorization");
    if (authHeader.startsWith("Bearer ") &&
        isValidToken(authHeader.substring(7))) {
      // Only a logged in user can keep the setup mode running
      resetWifiPortalTimer();
      return true;
    }
  }

  Log.info(F("WEB : NOT Authorized." CR));
  request->response()->send(401);
  return false;
}

bool BaseWebServer::isValidToken(const String &token) {
  // An empty token (no login done, or invalidated) must never match
  if (!token.length()) return false;

  if (token == _authToken) {
#if LOG_LEVEL == 6
    Log.verbose(F("WEB : Authorized with token." CR));
#endif
    return true;
  }

  if (!isSslEnabled() && token == _webConfig->getID()) {
#if LOG_LEVEL == 6
    Log.verbose(F("WEB : Authorized with device id." CR));
#endif
    return true;
  }
  return false;
}

bool BaseWebServer::isWifiPortalExpired() const {
  int timeout = _webConfig->getWifiPortalTimeout();
  if (timeout < ESPFWK_WIFI_PORTAL_MIN_TIMEOUT)
    timeout = ESPFWK_WIFI_PORTAL_MIN_TIMEOUT;

  if (LoopTimer::hasElapsed(_wifiPortalTimer,
                            static_cast<uint32_t>(timeout) * 1000U))
    return true;

  // Never in the middle of a firmware update, the idle time above still applies
  return !Update.isRunning() &&
         LoopTimer::hasElapsed(_wifiSetupTimer,
                               ESPFWK_WIFI_PORTAL_MAX_TIME * 1000U);
}

void BaseWebServer::loop() {
  if (!_server) return;

  // The user needs time to log in after connecting to the wifi. Only once, so
  // that a client that isn't logged in can't keep the setup mode running.
  if (_wifiSetup && !_wifiSetupClient && WiFi.softAPgetStationNum() > 0) {
    _wifiSetupClient = true;
    resetWifiPortalTimer();
  }

  if (_wifiSetup && isWifiPortalExpired()) {
    Log.notice(F("WEB : Wifi portal timeout, reboot device." CR));
    delay(500);
    ESP_RESET();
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
      networks[i][PARAM_ENCRYPTION] = WiFi.encryptionType(i);
    }

    unsigned int ret = serializeJson(doc, _wifiScanData);
    Log.notice(F("WEB : Scan complete %d, %s." CR), ret, _wifiScanData.c_str());
    _wifiScanTask = false;
  }
}

esp_err_t BaseWebServer::webHandleUploadFirmware(PsychicRequest *request,
                                                 String filename,
                                                 uint64_t index, uint8_t *data,
                                                 size_t len, bool final) {
  // PsychicHttp ignores the return value and continues with the rest of the
  // file, so a rejected upload must be skipped here. The reply is sent by
  // webHandleUploadResult() when the whole request has been received.
  if (!index) {
    // An update is still open if the connection was lost in the last upload
    abortUpload();
    _uploadReturn = 0;
    _uploadError = "";
  } else if (_uploadReturn != 0) {
    return ESP_FAIL;
  }

  if (!isAuthenticated(request)) {  // Has sent the reply
    return rejectUpload(401, "");
  }

  uint32_t maxSketchSpace = MAX_SKETCH_SPACE;
  Log.verbose(F("WEB : BaseWebHandler callback for /api/firmware." CR));

  if (!index) {
    String error;
    if (!validateFirmwareImage(data, len, error)) {
      Log.error(F("WEB : Rejected firmware upload: %s." CR), error.c_str());
      return rejectUpload(400, "not_firmware");
    }

#if defined(UPDATE_SIGN)
    bool skipSignature = !_signatureCheck;
#if defined(ESPFWK_UNSIGNED_UPLOAD)
    if (!skipSignature && request->hasParam("unsigned") &&
        request->getParam("unsigned")->value() == "1") {
      if (!isUnsignedUploadAllowed()) {
        Log.error(F("WEB : Upload without signature is not allowed." CR));
        return rejectUpload(403, "not_allowed");
      }
      skipSignature = true;
    }
#endif
#endif

    // The content length includes the multipart headers. A signed update needs
    // the exact file size (the signature is the last part of the file), so the
    // client sends it as api/firmware?size=<bytes>. A wrong value can only make
    // the update fail.
    size_t updateSize = request->contentLength();
    if (request->hasParam("size")) {
      long size = request->getParam("size")->value().toInt();
      if (size > 0 && static_cast<size_t>(size) < updateSize) updateSize = size;
    }

    if (!Update.begin(updateSize, U_FLASH, LED_BUILTIN)) {
      Log.error(F("WEB : Failed to start update, size %d, error %d." CR),
                updateSize, Update.getError());
      return Update.getError() == UPDATE_ERROR_SIZE
                 ? rejectUpload(413, "too_large")
                 : rejectUpload(500, "flash");
    } else {
#if defined(UPDATE_SIGN)
      allowUnsignedUpdate(skipSignature);
#endif
      Log.notice(F("WEB : Start firmware upload, max sketch size %d kb, size "
                   "%d kb." CR),
                 maxSketchSpace / 1024, updateSize / 1024);
    }
  }

  _uploadedSize += len;

  if (_uploadedSize > maxSketchSpace) {
    Log.error(F("WEB : Firmware file is too large." CR));
    return rejectUpload(413, "too_large");
  } else if (Update.write(data, len) != len) {
    Log.error(F("WEB : Failed writing firmware chunk, bytes: %d." CR), len);
    return rejectUpload(500, "flash");
  } else {
    EspSerial.print(".");
  }

  if (final) {
    EspSerial.print("\n");
    Log.notice(F("WEB : Finished firmware upload." CR));

    bool success = Update.end(true);
#if defined(UPDATE_SIGN)
    allowUnsignedUpdate(false);
#endif
    if (success) {
      Log.notice(F("WEB : Firmware verified and scheduled for reboot." CR));
      _uploadReturn = 200;
      _uploadedSize = 0;

      // The delay is long enough to send the reply first
      _rebootTimer = millis();
      _rebootTask = true;
    } else {
#if defined(UPDATE_SIGN)
      if (Update.getError() == UPDATE_ERROR_SIGN) {
        Log.error(F("WEB : Rejected firmware, signature is missing or not "
                    "valid." CR));
        return rejectUpload(400, "signature");
      }
#endif
      Log.error(F("WEB : Failed to finish firmware flashing, error %d." CR),
                Update.getError());
      return rejectUpload(500, "flash");
    }
  }

  return ESP_OK;
}

// Cleans up an upload that did not finish. _uploadedSize is 0 when no update
// has been started by a firmware upload.
void BaseWebServer::abortUpload() {
  if (_uploadedSize) Update.abort();
  _uploadedSize = 0;

  if (_tempFile) {
    String path = _tempFile.path();
    _tempFile.close();
    LittleFS.remove(path);
  }
}

esp_err_t BaseWebServer::rejectUpload(int code, const char *reason) {
  abortUpload();
  _uploadReturn = code;
  _uploadError = reason;
  return ESP_FAIL;
}

// Called once, when the whole request has been received
esp_err_t BaseWebServer::webHandleUploadResult(PsychicRequest *request,
                                               PsychicResponse *response) {
  int code = _uploadReturn;
  _uploadReturn = 0;

  if (code == 401) return ESP_FAIL;  // isAuthenticated() has sent the reply

  if (code == 200)
    return response->send(200, "application/json", "{\"success\":true}");

  if (code == 0) {  // No file, or the end of it is missing
    Log.error(F("WEB : Upload is not complete." CR));
    abortUpload();
    code = 400;
    _uploadError = "not_complete";
  }

  String json = "{\"success\":false,\"error\":\"";
  json += _uploadError;
  json += "\"}";
  return response->send(code, "application/json", json.c_str());
}

esp_err_t BaseWebServer::webHandleUploadFile(PsychicRequest *request,
                                             String filename, size_t index,
                                             uint8_t *data, size_t len,
                                             bool final) {
  // A rejected upload is skipped, see webHandleUploadFirmware()
  if (!index) {
    abortUpload();
    _uploadReturn = 0;
    _uploadError = "";
  } else if (_uploadReturn != 0) {
    return ESP_FAIL;
  }

  if (!isAuthenticated(request)) {  // Has sent the reply
    return rejectUpload(401, "");
  }

  uint32_t freeBytes = LittleFS.totalBytes() > LittleFS.usedBytes()
                           ? LittleFS.totalBytes() - LittleFS.usedBytes()
                           : 0;
  uint32_t maxFileSize = freeBytes > 4096 ? freeBytes - 4096 : 0;
  Log.verbose(
      F("WEB : BaseWebHandler callback for /api/filesystem/upload." CR));

  if (!index) {
    Log.notice(F("WEB : Start file upload, free space %d kb, size %d." CR),
               maxFileSize / 1024, request->contentLength());

    if (request->contentLength() > maxFileSize) {
      Log.error(F("WEB : File is too large to fit in file system." CR));
      return rejectUpload(413, "too_large");
    }

    _tempFile = LittleFS.open("/" + filename, "w");
    if (!_tempFile) {
      Log.error(F("WEB : Failed to create file for upload: %s." CR),
                filename.c_str());
      return rejectUpload(500, "write");
    }
  }

  if (len) {
    if (_tempFile.write(data, len) != len) {
      Log.error(F("WEB : Failed writing file data, requested %d bytes." CR),
                len);
      return rejectUpload(500, "write");
    }
    EspSerial.print(".");
  }

  if (final) {
    Log.notice(F("WEB : Finished file upload." CR));
    _tempFile.close();
    _uploadReturn = 200;
  }

  return ESP_OK;
}

esp_err_t BaseWebServer::webHandlePageNotFound(PsychicRequest *request) {
  PsychicResponse response(request);
  if (_wifiSetup) {
    // Temporary, a browser remembers a 301 also when https has been turned off
    response.setCode(302);
#if defined(ESPFWK_SETUP_HTTPS)
    if (isSslEnabled()) return response.redirect("https://192.168.4.1");
#endif
    return response.redirect("http://192.168.4.1");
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

  response.setCode(301);
  return response.redirect("/");
}

esp_err_t BaseWebServer::webHandleAuth(PsychicRequest *request) {
  PsychicResponse response(request);
  Log.notice(F("WEB : webServer callback for /api/auth." CR));
#if defined(ESPFWK_SETUP_HTTPS)
  if (isSslEnabled() && !isClaimed()) {
    sendNotClaimed(request);
    return ESP_OK;
  }
#endif
  if (isSslEnabled()) {
    // Slows down password guessing. Only in memory, a restart removes the lock
    if (_loginFailures >= ESPFWK_LOGIN_MAX_FAILURES) {
      if (!LoopTimer::hasElapsed(_loginTimer, ESPFWK_LOGIN_LOCK_TIME * 1000U)) {
        Log.warning(F("WEB : Too many failed logins, login is locked." CR));
        return response.send(429);
      }
      _loginFailures = 0;
    }

    Log.notice(F("WEB : Performing basic authentication." CR));

    if (!request->authenticate(_webConfig->getAdminUser(),
                               _webConfig->getAdminPass())) {
      // The UI tries an empty password when the page is loaded, not a guess
      // since the password can't be empty
      String empty =
          "Basic " + base64::encode(String(_webConfig->getAdminUser()) + ":");
      if (request->hasHeader("Authorization") &&
          request->header("Authorization") != empty) {
        _loginFailures++;
        _loginTimer = millis();
      }
      return response.send(401);
    }
    _loginFailures = 0;
  }

  // Generate unique auth token
  uint8_t buf[16];
  for (int i = 0; i < 16; i++) buf[i] = random(256);
  _authToken = base64::encode(buf, 16);

  // Use a small JsonDocument to avoid stack overflow on ESP32C3
  JsonDocument doc;
  doc[PARAM_TOKEN] = _authToken;

  response.addHeader("Content-Type", "application/json");
  String jsonStr;
  serializeJson(doc, jsonStr);
  return response.send(200, "application/json", jsonStr.c_str());
}

esp_err_t BaseWebServer::webHandleFileSystem(PsychicRequest *request,
                                             PsychicResponse *response,
                                             JsonVariant &json) {
  if (!isAuthenticated(request)) {
    return ESP_FAIL;
  }

  Log.notice(F("WEB : webServer callback for /api/filesystem." CR));
  JsonObject obj = json.as<JsonObject>();

  if (!obj[PARAM_COMMAND].isNull()) {
    if (obj[PARAM_COMMAND].as<String>() == String("dir")) {
      Log.notice(F("WEB : File system listing requested." CR));
      JsonDocument doc;

      doc[PARAM_TOTAL] = LittleFS.totalBytes();
      doc[PARAM_USED] = LittleFS.usedBytes();
      doc[PARAM_FREE] = LittleFS.totalBytes() - LittleFS.usedBytes();

      File root = LittleFS.open("/");
      File f = root.openNextFile();
      int i = 0;

      JsonArray arr = doc[PARAM_FILES].to<JsonArray>();
      while (f) {
        arr[i][PARAM_FILE] = "/" + String(f.name());
        arr[i][PARAM_SIZE] = static_cast<int>(f.size());
        f = root.openNextFile();
        i++;
      }
      f.close();
      root.close();

      String jsonStr;
      serializeJson(doc, jsonStr);
      return response->send(200, "application/json", jsonStr.c_str());
    } else if (obj[PARAM_COMMAND].as<String>() == String("del")) {
      Log.notice(F("WEB : File system delete requested." CR));

      if (!obj[PARAM_FILE].isNull()) {
        String f = obj[PARAM_FILE];
        if (f.length() > 96) {
          Log.warning(F("WEB : Filename to long." CR));
          return response->send(400);
        }
        LittleFS.remove(f);
        return response->send(200);
      } else {
        return response->send(400);
      }
    } else if (obj[PARAM_COMMAND].as<String>() == String("get")) {
      Log.notice(F("WEB : File system get requested." CR));
      if (!obj[PARAM_FILE].isNull()) {
        String f = obj[PARAM_FILE];
        if (f.length() > 96) {
          Log.warning(F("WEB : Filename to long." CR));
          return response->send(400);
        }

        if (LittleFS.exists(obj[PARAM_FILE].as<String>())) {
          File file = LittleFS.open(f, "r");

          if (file) {
            response->setContentType("application/octet-stream");
            response->setContentLength(file.size());
            response->sendHeaders();

            static uint8_t fs_chunk_buf[512];
            size_t len = 0;
            while (file.available()) {
              len = file.read(fs_chunk_buf, sizeof(fs_chunk_buf));
              response->sendChunk(fs_chunk_buf, len);
              if ((len & 0x3F) == 0) {
                delay(0);
              }
            }
            file.close();
            response->finishChunking();
          } else {
            return response->send(404);
          }
        } else {
          return response->send(404);
        }
      } else {
        return response->send(400);
      }
    } else {
      Log.warning(F("WEB : Unknown file system command." CR));
      return response->send(400);
    }
  } else {
    Log.warning(F("WEB : Unknown file system command." CR));
    return response->send(400);
  }
  return ESP_OK;
}

esp_err_t BaseWebServer::webHandleLanguageFileDownload(
    PsychicRequest *request, PsychicResponse *response) {
  if (!isAuthenticated(request)) {
    return ESP_FAIL;
  }

  if (!request->hasParam("file")) {
    return response->send(400);
  }

  String file = request->getParam("file")->value();
  if (!file.startsWith("/")) {
    file = "/" + file;
  }

  if (!isSafeLanguageFilePath(file)) {
    Log.warning(F("WEB : Invalid language file path." CR));
    return response->send(400);
  }

  Log.notice(F("WEB : File download requested for %s." CR), file.c_str());

  if (!LittleFS.exists(file)) {
    for (size_t i = 0; i < _embeddedLanguageCount; i++) {
      const EmbeddedFile &embedded = _embeddedLanguages[i];
      if (file.equals(embedded.name)) {
        Log.notice(F("WEB : Sending %s (Memory)." CR), file.c_str());
        response->setCode(200);
        response->setContentType("application/octet-stream");
        response->setContent(embedded.start,
                             static_cast<size_t>(embedded.end - embedded.start));
        return response->send();
      }
    }

    Log.warning(F("WEB : File %s does not exist, returning 404." CR),
                file.c_str());
    return response->send(404);
  }

  File f = LittleFS.open(file, "r");
  if (!f) {
    return response->send(404);
  }
  size_t fileSize = f.size();
  Log.notice(F("WEB : Sending file %s, size %d bytes, free heap %d." CR),
             file.c_str(), fileSize, ESP.getFreeHeap());

  response->setContentType("application/octet-stream");
  response->setContentLength(fileSize);
  response->sendHeaders();

  static uint8_t dl_chunk_buf[512];
  size_t len = 0;
  while (f.available()) {
    len = f.read(dl_chunk_buf, sizeof(dl_chunk_buf));
    response->sendChunk(dl_chunk_buf, len);
    if ((len & 0x3F) == 0) {
      delay(0);
    }
  }
  f.close();
  return response->finishChunking();
}

esp_err_t BaseWebServer::webHandleWifiScan(PsychicRequest *request) {
  PsychicResponse response(request);
  if (!isAuthenticated(request)) {
    return ESP_FAIL;
  }

  Log.notice(F("WEB : webServer callback for /api/wifi/scan." CR));
  _wifiScanTask = true;
  _wifiScanData = "";

  JsonDocument doc;
  doc[PARAM_SUCCESS] = true;
  doc[PARAM_MESSAGE] = "Scheduled wifi scanning";
  doc[PARAM_MESSAGE_CODE] = ESPFWK_WEB_ERR("WIFI_SCAN_SCHEDULED");

  response.addHeader("Content-Type", "application/json");
  String jsonStr;
  serializeJson(doc, jsonStr);
  return response.send(200, "application/json", jsonStr.c_str());
}

esp_err_t BaseWebServer::webHandleWifiScanStatus(PsychicRequest *request) {
  PsychicResponse response(request);
  if (!isAuthenticated(request)) {
    return ESP_FAIL;
  }

#if LOG_LEVEL == 6
  Log.verbose(F("WEB : webServer callback for /api/wifi/scan/status." CR));
#endif

  if (_wifiScanTask || !_wifiScanData.length()) {
    JsonDocument doc;
    doc[PARAM_STATUS] = static_cast<bool>(_wifiScanTask);
    doc[PARAM_SUCCESS] = false;
    doc[PARAM_MESSAGE] =
        _wifiScanTask ? "Wifi scanning running" : "No scanning running";
    doc[PARAM_MESSAGE_CODE] =
        _wifiScanTask ? ESPFWK_WEB_ERR("WIFI_SCAN_RUNNING") : ESPFWK_WEB_ERR("WIFI_SCAN_NOT_RUNNING");

    response.addHeader("Content-Type", "application/json");
    String jsonStr;
    serializeJson(doc, jsonStr);
    return response.send(200, "application/json", jsonStr.c_str());
  } else {
    response.setContent(_wifiScanData.c_str());
    response.setCode(200);
    return response.send();
  }

  return ESP_OK;
}

esp_err_t BaseWebServer::webHandleRestart(PsychicRequest *request) {
  PsychicResponse response(request);
  if (!isAuthenticated(request)) {
    return ESP_FAIL;
  }

  Log.notice(F("WEB : webServer callback for /api/restart." CR));
  JsonDocument doc;
  doc[PARAM_STATUS] = true;
  doc[PARAM_SUCCESS] = true;
  doc[PARAM_MESSAGE] = "Restarting...";
  doc[PARAM_MESSAGE_CODE] = ESPFWK_WEB_ERR("RESTARTING");

  response.addHeader("Content-Type", "application/json");
  String jsonStr;
  serializeJson(doc, jsonStr);
  response.send(200, "application/json", jsonStr.c_str());
  _rebootTimer = millis();
  _rebootTask = true;
  return ESP_OK;
}

esp_err_t BaseWebServer::webHandlePing(PsychicRequest *request) {
  PsychicResponse response(request);
#if LOG_LEVEL == 6
  Log.verbose(F("WEB : webServer callback for /api/ping." CR));
#endif
  bool auth = false;

  if (request->hasHeader("Authorization")) {
    String authHeader = request->header("Authorization");
    auth = authHeader.startsWith("Bearer ") &&
           isValidToken(authHeader.substring(7));
  }

  JsonDocument doc;
  doc[PARAM_STATUS] = true;
  doc[PARAM_AUTHENTICATED] = auth;
#if defined(ESPFWK_SETUP_HTTPS)
  // Lets the UI know that it must ask for a new admin password
  bool claimed = !isSslEnabled() || isClaimed();
  doc["claimed"] = claimed;
  // An open page keeps the setup mode running, also while the user chooses the
  // first password
  if (auth || !claimed) resetWifiPortalTimer();
#else
  if (auth) resetWifiPortalTimer();
#endif
  // Lets the UI offer a factory reset when the password is lost
  doc["wifi_setup"] = _wifiSetup;
#if defined(ESPFWK_UNSIGNED_UPLOAD)
  doc["unsigned_upload"] = isUnsignedUploadAllowed();
#endif

  response.addHeader("Content-Type", "application/json");
  String jsonStr;
  serializeJson(doc, jsonStr);
  return response.send(200, "application/json", jsonStr.c_str());
}

#if defined(ESPFWK_SETUP_HTTPS)
// Sets the admin password. Only over https. While no password is set it is
// accepted without login (the first one to set it owns the device), when a
// password exists the caller must be logged in.
esp_err_t BaseWebServer::webHandleAdminPassword(PsychicRequest *request,
                                                PsychicResponse *response,
                                                JsonVariant &json) {
  Log.notice(F("WEB : webServer callback for /api/admin/password." CR));

  if (!isSslEnabled()) {
    return response->send(403, "application/json", "{\"success\":false}");
  }

  if (isClaimed() && !isAuthenticated(request)) {
    return ESP_FAIL;
  }

  String password = json["password"].as<String>();
  if (password.length() < ESPFWK_ADMIN_PASS_MIN_LENGTH ||
      password.length() > ESPFWK_ADMIN_PASS_MAX_LENGTH) {
    Log.warning(F("WEB : Rejected admin password, length %d." CR),
                password.length());
    return response->send(400, "application/json",
                          "{\"success\":false,\"message_code\":"
                          "\"ADMIN_PASSWORD_LENGTH\"}");
  }

  JsonDocument doc;
  doc[PARAM_ADMIN_PASS] = password;
  JsonObject obj = doc.as<JsonObject>();
  _webConfig->parseJson(obj);
  if (!_webConfig->saveFile()) {
    return response->send(500, "application/json", "{\"success\":false}");
  }

  _authToken = "";  // Everyone has to log in again
  if (_serialWs) _serialWs->logout();
  Log.notice(F("WEB : Admin password updated." CR));
  return response->send(200, "application/json", "{\"success\":true}");
}
#endif

void BaseWebServer::setupWebHandlers() {
  if (!_server) return;

  Log.notice(F("WEB : Setting up async web handlers." CR));

  _server->on(
      "/", HTTP_GET,
      (PsychicHttpRequestCallback)std::bind(&BaseWebServer::webReturnIndexHtml,
                                            this, std::placeholders::_1));
  _server->on(
      "/index.html", HTTP_GET,
      (PsychicHttpRequestCallback)std::bind(&BaseWebServer::webReturnIndexHtml,
                                            this, std::placeholders::_1));
  _server->on("/js/app.js", HTTP_GET,
              (PsychicHttpRequestCallback)std::bind(
                  &BaseWebServer::webReturnAppJs, this, std::placeholders::_1));
  _server->on(
      "/css/app.css", HTTP_GET,
      (PsychicHttpRequestCallback)std::bind(&BaseWebServer::webReturnAppCss,
                                            this, std::placeholders::_1));
  _server->on(
      "/favicon.ico", HTTP_GET,
      (PsychicHttpRequestCallback)std::bind(&BaseWebServer::webReturnFavicon,
                                            this, std::placeholders::_1));
  _server->on("/api/auth", HTTP_GET,
              (PsychicHttpRequestCallback)std::bind(
                  &BaseWebServer::webHandleAuth, this, std::placeholders::_1));
  _server->on("/api/wifi/status", HTTP_GET,
              (PsychicHttpRequestCallback)std::bind(
                  &BaseWebServer::webHandleWifiScanStatus, this,
                  std::placeholders::_1));
  _server->on(
      "/api/wifi", HTTP_GET,
      (PsychicHttpRequestCallback)std::bind(&BaseWebServer::webHandleWifiScan,
                                            this, std::placeholders::_1));
  _server->on(
      "/api/restart", HTTP_GET,
      (PsychicHttpRequestCallback)std::bind(&BaseWebServer::webHandleRestart,
                                            this, std::placeholders::_1));
  _server->on("/api/ping", HTTP_GET,
              (PsychicHttpRequestCallback)std::bind(
                  &BaseWebServer::webHandlePing, this, std::placeholders::_1));

#if defined(ESPFWK_SETUP_HTTPS)
  _server->on("/api/admin/password", HTTP_POST,
              (PsychicJsonRequestCallback)std::bind(
                  &BaseWebServer::webHandleAdminPassword, this,
                  std::placeholders::_1, std::placeholders::_2,
                  std::placeholders::_3));
#endif

  PsychicUploadHandler *fileUploadHandler = new PsychicUploadHandler();
  fileUploadHandler->onUpload((PsychicUploadCallback)std::bind(
      &BaseWebServer::webHandleUploadFile, this, std::placeholders::_1,
      std::placeholders::_2, std::placeholders::_3, std::placeholders::_4,
      std::placeholders::_5, std::placeholders::_6));
  fileUploadHandler->onRequest((PsychicHttpRequestCallback)std::bind(
      &BaseWebServer::webHandleUploadResult, this, std::placeholders::_1,
      std::placeholders::_2));
  _server->on("/api/filesystem/upload", HTTP_POST, fileUploadHandler);
  _server->on(
      "/api/filesystem", HTTP_POST,
      (PsychicJsonRequestCallback)std::bind(
          &BaseWebServer::webHandleFileSystem, this, std::placeholders::_1,
          std::placeholders::_2, std::placeholders::_3));
  _server->on(
      "/api/language", HTTP_GET,
      (PsychicHttpRequestCallback)std::bind(
          &BaseWebServer::webHandleLanguageFileDownload, this,
          std::placeholders::_1, std::placeholders::_2));

  PsychicUploadHandler *firmwareUploadHandler = new PsychicUploadHandler();

  firmwareUploadHandler->onUpload((PsychicUploadCallback)std::bind(
      &BaseWebServer::webHandleUploadFirmware, this, std::placeholders::_1,
      std::placeholders::_2, std::placeholders::_3, std::placeholders::_4,
      std::placeholders::_5, std::placeholders::_6));
  firmwareUploadHandler->onRequest((PsychicHttpRequestCallback)std::bind(
      &BaseWebServer::webHandleUploadResult, this, std::placeholders::_1,
      std::placeholders::_2));
  _server->on("/api/firmware", HTTP_POST, firmwareUploadHandler);
  _server->on("*", HTTP_OPTIONS,
              [](PsychicRequest *request, PsychicResponse *response) {
#if LOG_LEVEL == 6
                Log.verbose(F("WEB : Got OPTIONS request url=%s." CR),
                            request->url().c_str());
#endif
                return response->send(200);
              });
  _server->onNotFound(
      [this](PsychicRequest *request, PsychicResponse *response) {
        return webHandlePageNotFound(request);
      });
}

bool BaseWebServer::setupWebServer(bool skipSSL, SerialWebSocket *serialWs,
                                   Print *secondary) {
  Log.notice(F("WEB : Configuring web server." CR));
  _serialWs = serialWs;
  auto validator = [this](const String &token) { return isValidToken(token); };

  // Check for SSL certificates first
#if defined(ESPFWK_PSYCHIC_SSL)
  if (!skipSSL) {
    File fCert = LittleFS.open("/server.crt");
    if (fCert) {
      Log.notice(F("WEB : Found server certificate /server.crt." CR));
      _sslCert = fCert.readString();
      fCert.close();

      File fKey = LittleFS.open("/server.key");
      if (fKey) {
        Log.notice(F("WEB : Found server certificate /server.key." CR));
        _sslKey = fKey.readString();
        fKey.close();
      }
    }
  }

  if (isSslEnabled()) {
    // SSL certificates available - use HTTPS server
    PsychicHttpsServer *httpsServer = new PsychicHttpsServer();
    httpsServer->ssl_config.httpd.max_uri_handlers = 10;
    _server.reset(httpsServer);
    _server->config.max_uri_handlers = 15;
    _redirectServer.reset(new PsychicHttpServer());
  } else {
    // No SSL certificates - use plain HTTP
    _server.reset(new PsychicHttpServer());
    _server->config.max_uri_handlers = 15;
  }
#else
  _server.reset(new PsychicHttpServer());
  _server->config.max_uri_handlers = 15;
#endif

  // Start the server
#if defined(ESPFWK_PSYCHIC_SSL)
  if (isSslEnabled()) {
    Log.notice(F("WEB : Starting web server using SSL." CR));
    PsychicHttpsServer *httpsServer =
        static_cast<PsychicHttpsServer *>(_server.get());
    httpsServer->setCertificate(_sslCert.c_str(), _sslKey.c_str());
    _server->setPort(443);

    // Register WebSocket handler BEFORE starting server (required in v2.1.1)
    if (serialWs) {
      serialWs->begin(_server.get(), secondary, validator);
    }

    setupWebHandlers();
    _server->start();

    _redirectServer->config.ctrl_port =
        20424;  // just a random port different from the default one
    _redirectServer->setPort(80);
    _redirectServer->onNotFound(
        [](PsychicRequest *request, PsychicResponse *response) {
          Log.notice(F("WEB : Redirecting HTTP to HTTPS for %s." CR),
                     request->url().c_str());
          String url = "https://" + request->host() + request->url();
          // Temporary, a browser remembers a 301 also when https has been
          // turned off
          response->setCode(302);
          return response->redirect(url.c_str());
        });
    _redirectServer->start();
  } else {
    Log.notice(F("WEB : Starting web server without SSL." CR));
    _server->setPort(80);

    // Register WebSocket handler BEFORE starting server (required in v2.1.1)
    if (serialWs) {
      serialWs->begin(_server.get(), secondary, validator);
    }

    setupWebHandlers();
    _server->start();
  }
#else
  Log.notice(F("WEB : Starting web server." CR));
  _server->setPort(80);
  _server->start();
  setupWebHandlers();
#endif

  MDNS.begin(_webConfig->getMDNS());
  MDNS.addService("http", "tcp", 80);
  MDNS.addServiceTxt("http", "tcp", "ver", CFG_APPVER);
  MDNS.addServiceTxt("http", "tcp", "app", CFG_APPNAME);
  MDNS.addServiceTxt("http", "tcp", "id", _webConfig->getID());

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

  if (_webConfig->isCorsAllowed()) {
    DefaultHeaders::Instance().addHeader("Access-Control-Allow-Origin", "*");
    DefaultHeaders::Instance().addHeader("Access-Control-Allow-Methods",
                                         "GET, POST, PUT, DELETE, OPTIONS");
    DefaultHeaders::Instance().addHeader("Access-Control-Allow-Headers",
                                         "Content-Type, Authorization, Accept");
    DefaultHeaders::Instance().addHeader("Access-Control-Max-Age", "86400");
  }

  Log.notice(F("WEB : Web server started." CR));
  return true;
}

#endif  // ESPFWK_PSYCHIC_HTTP

#endif  // !ESPFWK_DISABLE_WEBSERVER

// EOF
