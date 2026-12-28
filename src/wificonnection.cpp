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
#ifndef ESPFWK_DISABLE_WIFI

#ifdef ESP8266
#include <ESP8266WiFi.h>
#else
#include <WiFi.h>
#endif

#include <improvWiFi/ImprovWiFi.h>

#include <espframework.hpp>
#include <led.hpp>
#include <log.hpp>
#include <looptimer.hpp>
#include <utils.hpp>
#include <wificonnection.hpp>

const int NTP_PACKET_SIZE =
    48;  // NTP time stamp is in the first 48 bytes of the message

const char *resetFilename = "/reset.dat";

WifiConnection::WifiConnection(WifiConfigInterface *cfg, String apSSID,
                               String apPWD, String apMDNS, String userSSID,
                               String userPWD) {
  _wifiConfig = cfg;
  _apSSID = apSSID;
  _apPWD = apPWD;
  _apMDNS = apMDNS;
  _userSSID = userSSID;
  _userPWD = userPWD;
}

void WifiConnection::init() {
  readReset();
  Log.notice(F("WIFI: Current reset counter %d." CR), _resetCounter);
  _resetCounter++;
  writeReset();
}

void WifiConnection::readReset() {
  File file = LittleFS.open(resetFilename, "r");

  if (file) {
    file.read(reinterpret_cast<uint8_t *>(&this->_resetCounter),
              sizeof(_resetCounter));
    file.close();
  } else {
    Log.warning(F("WIFI: Failed to read reset counter." CR));
    _resetCounter = 0;
  }

  _initialResetCounter = _resetCounter;
}

void WifiConnection::writeReset() {
  if (_initialResetCounter == _resetCounter) return;

  File file = LittleFS.open(resetFilename, "w");

  if (file) {
    file.write(reinterpret_cast<uint8_t *>(&this->_resetCounter),
               sizeof(_resetCounter));
    file.close();
  } else {
    Log.warning(F("WIFI: Failed to write reset counter." CR));
    _resetCounter = 0;
  }

  _initialResetCounter = _resetCounter;
}

bool WifiConnection::hasConfig() {
  if (_userSSID.length()) return true;
  if (strlen(_wifiConfig->getWifiSSID(0))) return true;
#ifdef ESP8266
  String ssid = WiFi.SSID();
  String pwd = WiFi.psk();
  if (ssid.length()) {
    Log.notice(F("WIFI: Found credentials in EEPORM." CR));
    _wifiConfig->setWifiSSID(ssid, 0);

    if (WiFi.psk().length()) _wifiConfig->setWifiPass(WiFi.psk(), 0);

    _wifiConfig->saveFile();
    return true;
  }
#endif
  return false;
}

bool WifiConnection::isConnected() { return WiFi.status() == WL_CONNECTED; }

String WifiConnection::getIPAddress() { return WiFi.localIP().toString(); }

bool WifiConnection::isDoubleResetDetected() {
  if (_userSSID.length())
    return false;  // Ignore this if we have hardcoded settings.

  return _resetCounter > _minResetCount;
}

void WifiConnection::stopDoubleReset() {
  Log.notice(F("WIFI: Stop double reset detection." CR));
  _resetCounter = 0;
  writeReset();
}

void WifiConnection::startAP(wifi_mode_t _mode) {
  IPAddress local(192, 168, 4, 1);
  IPAddress subnet(255, 255, 255, 0);

  if (_enableImprov) {
    Log.notice(F("WIFI: Setting up improvWiFi." CR));
    ledOn(LedColor::PURPLE);

    _improvWiFi = new ImprovWiFi(CFG_APPNAME, CFG_APPVER, platform,
                                 _wifiConfig->getMDNS());
    _improvWiFi->setWiFiCallback(
        std::bind(&WifiConnection::improveSetWifiCredentials, this,
                  std::placeholders::_1, std::placeholders::_2));
    // _improvWiFi->setInfoCallback(std::bind(&WifiConnection::improveInfo,
    // this, std::placeholders::_1));
    // _improvWiFi->setDebugCallback(std::bind(&WifiConnection::improveDebug,
    // this, std::placeholders::_1));
  }

  WiFi.mode(_mode);

  if (!WiFi.softAPConfig(local, local, subnet)) {
    Log.notice(F("WIFI: Failed to configure access point." CR));
    return;
  }

  Log.notice(F("WIFI: Creating AP with %s." CR), _apSSID.c_str());
  if (!WiFi.softAP(_apSSID.c_str(), _apPWD.c_str())) {
    Log.notice(F("WIFI: Failed to create access point." CR));
    return;
  }

#ifdef ESPFWK_REDUCE_WIFI_POWER
  Log.notice(F("WIFI: Reducing wifi power for c3 chip." CR));
  WiFi.setTxPower(WIFI_POWER_8_5dBm);  // Required for ESP32C3 Mini
#endif

  Log.notice(F("WIFI: Starting dns server." CR));
  _dnsServer = new DNSServer();
  if (_dnsServer) {
    _dnsServer->setErrorReplyCode(DNSReplyCode::NoError);
    if (!_dnsServer->start(53, "*", local)) {
      Log.error(F("WIFI: Failed to start dns server." CR));
    }
  } else {
    Log.error(F("WIFI: Failed to create dns server." CR));
  }

  Log.notice(F("WIFI: Access point created %s." CR),
             WiFi.softAPIP().toString().c_str());
}

#if !defined(ESP8266)
// Arduino only connects again after some of the reasons, and only to the same
// access point when one was selected. Without this the device could stay
// offline until it was restarted.
void WifiConnection::checkConnection() {
  if (!_hasConnected) return;

  if (WiFi.isConnected()) {
    _connectedTimer = millis();
    return;
  }

  if (!LoopTimer::hasElapsed(_connectedTimer, ESPFWK_WIFI_RECONNECT_TIME))
    return;

  Log.warning(F("WIFI: Connection lost, reason %d, connecting again." CR),
              _disconnectReason);
  WiFi.disconnect();  // Stops an ongoing attempt, needed for a new search
  connectAsync(_ssid, _pass, WiFi.getMode());
  _connectedTimer = millis();
}
#endif

void WifiConnection::loop() {
#if !defined(ESP8266)
  checkConnection();
#endif

  if (LoopTimer::hasElapsed(_timer, _timeout)) {
    _timer = millis();
    _resetCounter = 0;
    writeReset();
  }

  if (_dnsServer) {
    _dnsServer->processNextRequest();
  }

  if (_improvWiFi) {
    _improvWiFi->loop();

    if (_improvWiFi->isConfigInitiated()) {
      ledOn(LedColor::YELLOW);
    }

    if (_improvWiFi->isConfigCompleted()) {
      delay(500);
      ESP_RESET();
    }
  }
}

const uint8_t *WifiConnection::findStrongestAP(String &ssid) {
#ifdef ESP8266
  uint8 *ptr = (unsigned char *)ssid.c_str();
  int noNetwork = WiFi.scanNetworks(false, false, 0, ptr);
#else
  int noNetwork = WiFi.scanNetworks(false, false, false, 300, 0, ssid.c_str());
#endif

  for (int i = 0; i < noNetwork; i++) {
    Log.notice(F("WIFI: Found the following networks ssid: %s bssid: %s, rssi: "
                 "%d channel: %d." CR),
               WiFi.SSID(i).c_str(), WiFi.BSSIDstr(i).c_str(), WiFi.RSSI(i),
               WiFi.channel(i));
  }

  for (int i = 0; i < noNetwork; i++) {
    if (WiFi.SSID(i).equals(ssid)) {
      Log.notice(F("WIFI: Using ssid: %s bssid: %s, rssi: %d channel: %d." CR),
                 WiFi.SSID(i).c_str(), WiFi.BSSIDstr(i).c_str(), WiFi.RSSI(i),
                 WiFi.channel(i));
      return WiFi.BSSID(i);
    }
  }

  return NULL;
}

void WifiConnection::connectAsync(String ssid, String pass, wifi_mode_t mode) {
#if !defined(ESP8266)
  _ssid = ssid;
  _pass = pass;
#endif
  WiFi.persistent(true);
  WiFi.mode(mode);

#ifdef ESPFWK_REDUCE_WIFI_POWER
  Log.notice(F("WIFI: Reducing wifi power for c3 chip." CR));
  WiFi.setTxPower(WIFI_POWER_8_5dBm);  // Required for ESP32C3 Mini
#endif
  if (_userSSID.length()) {
    Log.notice(F("WIFI: Connecting to wifi using hardcoded settings %s." CR),
               _userSSID.c_str());
    WiFi.begin(_userSSID.c_str(), _userPWD.c_str());
  } else {
    Log.notice(F("WIFI: Connecting to wifi using stored settings %s." CR),
               ssid.c_str());

    if (_wifiConfig->getWifiScanAP()) {
      const uint8_t *bssid = findStrongestAP(ssid);
      WiFi.begin(ssid, pass, 0, bssid);
      // WiFi.begin(ssid, pass, findStrongestChannel(ssid));
    } else {
      WiFi.begin(ssid, pass);
    }
  }
}

bool WifiConnection::waitForConnection(int maxTime) {
#if LOG_LEVEL == 6
  WiFi.printDiag(EspSerial);
#endif
  int i = 0;
  while (WiFi.status() != WL_CONNECTED) {
    delay(100);

    if (i % 10 == 0) EspSerial.print(".");

    if (i++ > (maxTime * 10)) {
      Log.error(F("WIFI: Failed to connect to wifi %d" CR), WiFi.status());
      WiFi.disconnect();
      EspSerial.print(CR);
      return false;  // Return to main that we have failed to connect.
    }
  }
  EspSerial.print(CR);
  Log.notice(F("WIFI: Connected to wifi %s ip=%s." CR), WiFi.SSID().c_str(),
             getIPAddress().c_str());
  Log.notice(F("WIFI: Using mDNS name %s." CR), _wifiConfig->getMDNS());

#if !defined(ESP8266)
  if (!_hasConnected) {
    WiFi.onEvent(
        [this](arduino_event_id_t, arduino_event_info_t info) {
          // Not the reason for our own disconnect in checkConnection()
          if (info.wifi_sta_disconnected.reason != WIFI_REASON_ASSOC_LEAVE)
            _disconnectReason = info.wifi_sta_disconnected.reason;
        },
        ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  }
  _hasConnected = true;
  _connectedTimer = millis();
#endif
  return true;
}

bool WifiConnection::connect(bool wifiDirect, wifi_mode_t mode) {
  int timeout = _wifiConfig->getWifiConnectionTimeout();

  if (wifiDirect) {
    connectAsync(_wifiConfig->getWifiDirectSSID(),
                 _wifiConfig->getWifiDirectPass(), mode);
    if (waitForConnection(timeout)) {
      Log.notice(F("WIFI: Connected to direct SSID." CR));
      return true;
    }
  } else {
    connectAsync(_wifiConfig->getWifiSSID(0), _wifiConfig->getWifiPass(0),
                 mode);
    if (!waitForConnection(timeout)) {
      Log.warning(F("WIFI: Failed to connect to first SSID %s." CR),
                  _wifiConfig->getWifiSSID(0));

      if (strlen(_wifiConfig->getWifiSSID(1))) {
        connectAsync(_wifiConfig->getWifiSSID(1), _wifiConfig->getWifiPass(1),
                     mode);
        if (waitForConnection(timeout)) {
          Log.notice(F("WIFI: Connected to second SSID %s." CR),
                     _wifiConfig->getWifiSSID(1));
          return true;
        }
      }

      Log.warning(F("WIFI: Failed to connect to any SSID." CR));
      return false;
    }

    return true;
  }

  return false;
}

bool WifiConnection::disconnect() {
  Log.notice(F("WIFI: Erasing stored WIFI credentials." CR));
  return WiFi.disconnect(true);  // Erase WIFI credentials
}

void WifiConnection::timeSync(String timeZone) {
  LoopTimer timeout(10000);

  configTime(0, 0, "pool.ntp.org", "time.nist.gov", "time.google.com");

  Log.notice(F("WIFI: Waiting for NTP sync."));
  time_t now = time(nullptr);

  while (now < 8 * 3600 * 2) {
    if (timeout.hasExpired()) {
      Log.error(F("WIFI: Failed to sync time." CR));
      return;
    }

    delay(500);
    EspSerial.print(".");
    now = time(nullptr);
  }

  EspSerial.print(CR);

  struct tm timeinfo;
  getLocalTime(&timeinfo);

  // List of timezone configuration can be found here;
  // https://github.com/nayarsystems/posix_tz_db/blob/master/zones.csv
  if (timeZone.length()) {
    setenv("TZ", timeZone.c_str(), 1);
    tzset();
  }

  getLocalTime(&timeinfo);
  Log.notice(F("WIFI: Current time: %s."), asctime(&timeinfo));
}

void WifiConnection::improveSetWifiCredentials(const char *ssid,
                                               const char *password) {
  _wifiConfig->setWifiSSID(ssid, 0);
  _wifiConfig->setWifiPass(password, 0);
  _wifiConfig->saveFile();
}

void WifiConnection::improveInfo(const char *info) {}

void WifiConnection::improveDebug(const char *debug) {}

#endif  // ESPFWK_DISABLE_WIFI

// EOF
