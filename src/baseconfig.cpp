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
#include <baseconfig.hpp>
#include <cstdio>
#include <espframework.hpp>
#include <log.hpp>

#if !defined(ESP8266)
#include <Preferences.h>
#include <esp_partition.h>
#include <nvs_flash.h>
#endif

BaseConfig::BaseConfig(String baseMDNS, String fileName) {
  char buf[30];
#if defined(ESP8266)
  snprintf(buf, sizeof(buf), "%06x", (unsigned int)ESP.getChipId());
#else  // defined (ESP32)
  uint32_t chipId = 0;
  for (int i = 0; i < 17; i = i + 8) {
    chipId |= ((ESP.getEfuseMac() >> (40 - i)) & 0xff) << i;
  }
  snprintf(&buf[0], sizeof(buf), "%06x", chipId);
#endif
  _id = String(buf);
  snprintf(buf, sizeof(buf), "%s%s", baseMDNS.c_str(), _id.c_str());
  _mDNS = String(buf);
  _fileName = fileName;
  _saveNeeded = false;
#if LOG_LEVEL == 6
  Log.verbose(F("CFG : Creating hostname=%s, id=%s." CR), _mDNS.c_str(),
              _id.c_str());
#endif
}

void BaseConfig::createJsonWifi(JsonObject& doc) const {
#if LOG_LEVEL == 6
  Log.verbose(F("CFG : Create json (wifi)." CR));
#endif
  doc[PARAM_MDNS] = getMDNS();
  doc[PARAM_SSID] = getWifiSSID(0);
  doc[PARAM_SSID2] = getWifiSSID(1);
  doc[PARAM_PASS] = getWifiPass(0);
  doc[PARAM_PASS2] = getWifiPass(1);
  doc[PARAM_DIRECT_SSID] = getWifiDirectSSID();
  doc[PARAM_DIRECT_PASS] = getWifiDirectPass();
  doc[PARAM_WIFI_PORTAL_TIMEOUT] = getWifiPortalTimeout();
  doc[PARAM_WIFI_CONNECT_TIMEOUT] = getWifiConnectionTimeout();
  doc[PARAM_SCAN_AP] = getWifiScanAP();
}

void BaseConfig::parseJsonWifi(JsonObject& doc) {
#if LOG_LEVEL == 6
  Log.verbose(F("CFG : Parsing json (wifi)." CR));
#endif
  if (!doc[PARAM_MDNS].isNull()) setMDNS(doc[PARAM_MDNS]);
  if (!doc[PARAM_SSID].isNull()) setWifiSSID(doc[PARAM_SSID], 0);
  if (!doc[PARAM_PASS].isNull()) setWifiPass(doc[PARAM_PASS], 0);
  if (!doc[PARAM_SSID2].isNull()) setWifiSSID(doc[PARAM_SSID2], 1);
  if (!doc[PARAM_PASS2].isNull()) setWifiPass(doc[PARAM_PASS2], 1);
  if (!doc[PARAM_DIRECT_SSID].isNull())
    setWifiDirectSSID(doc[PARAM_DIRECT_SSID]);
  if (!doc[PARAM_DIRECT_PASS].isNull())
    setWifiDirectPass(doc[PARAM_DIRECT_PASS]);
  if (!doc[PARAM_WIFI_PORTAL_TIMEOUT].isNull())
    this->setWifiPortalTimeout(doc[PARAM_WIFI_PORTAL_TIMEOUT].as<int>());
  if (!doc[PARAM_WIFI_CONNECT_TIMEOUT].isNull())
    this->setWifiConnectionTimeout(doc[PARAM_WIFI_CONNECT_TIMEOUT].as<int>());
  if (!doc[PARAM_SCAN_AP].isNull())
    setWifiScanAP(doc[PARAM_SCAN_AP].as<bool>());

  _saveNeeded = true;
}

void BaseConfig::createJsonOta(JsonObject& doc) const {
#if LOG_LEVEL == 6
  Log.verbose(F("CFG : Create json (ota)." CR));
#endif
  doc[PARAM_OTA_URL] = getOtaURL();
}

void BaseConfig::parseJsonOta(JsonObject& doc) {
#if LOG_LEVEL == 6
  Log.verbose(F("CFG : Parsing json (ota)." CR));
#endif
  if (!doc[PARAM_OTA_URL].isNull()) setOtaURL(doc[PARAM_OTA_URL]);

  _saveNeeded = true;
}

void BaseConfig::createJsonPush(JsonObject& doc) const {
#if LOG_LEVEL == 6
  Log.verbose(F("CFG : Create json (push)." CR));
#endif
  JsonArray headers;

  doc[PARAM_HTTP_POST_TARGET] = getTargetHttpPost();
  doc[PARAM_HTTP_POST_TCP] = getTcpHttpPost();
  doc[PARAM_HTTP_POST_HEADER1] = getHeader1HttpPost();
  doc[PARAM_HTTP_POST_HEADER2] = getHeader2HttpPost();
  doc[PARAM_HTTP_POST2_TARGET] = getTargetHttpPost2();
  doc[PARAM_HTTP_POST2_HEADER1] = getHeader1HttpPost2();
  doc[PARAM_HTTP_POST2_HEADER2] = getHeader2HttpPost2();
  doc[PARAM_HTTP_GET_TARGET] = getTargetHttpGet();
  doc[PARAM_HTTP_GET_HEADER1] = getHeader1HttpGet();
  doc[PARAM_HTTP_GET_HEADER2] = getHeader2HttpGet();
  doc[PARAM_INFLUXDB2_TARGET] = getTargetInfluxDB2();
  doc[PARAM_INFLUXDB2_ORG] = getOrgInfluxDB2();
  doc[PARAM_INFLUXDB2_BUCKET] = getBucketInfluxDB2();
  doc[PARAM_INFLUXDB2_TOKEN] = getTokenInfluxDB2();
  doc[PARAM_MQTT_TARGET] = getTargetMqtt();
  doc[PARAM_MQTT_PORT] = getPortMqtt();
  doc[PARAM_MQTT_USER] = getUserMqtt();
  doc[PARAM_MQTT_PASS] = getPassMqtt();
  doc[PARAM_PUSH_TIMEOUT] = getPushTimeout();
}

void BaseConfig::parseJsonPush(JsonObject& doc) {
#if LOG_LEVEL == 6
  Log.verbose(F("CFG : Parsing json (push)." CR));
#endif
  if (!doc[PARAM_HTTP_POST_TARGET].isNull())
    setTargetHttpPost(doc[PARAM_HTTP_POST_TARGET]);
  if (!doc[PARAM_HTTP_POST_TCP].isNull())
    setTcpHttpPost(doc[PARAM_HTTP_POST_TCP].as<bool>());
  if (!doc[PARAM_HTTP_POST_HEADER1].isNull())
    setHeader1HttpPost(doc[PARAM_HTTP_POST_HEADER1]);
  if (!doc[PARAM_HTTP_POST_HEADER2].isNull())
    setHeader2HttpPost(doc[PARAM_HTTP_POST_HEADER2]);

  if (!doc[PARAM_HTTP_POST2_TARGET].isNull())
    setTargetHttpPost2(doc[PARAM_HTTP_POST2_TARGET]);
  if (!doc[PARAM_HTTP_POST2_HEADER1].isNull())
    setHeader1HttpPost2(doc[PARAM_HTTP_POST2_HEADER1]);
  if (!doc[PARAM_HTTP_POST2_HEADER2].isNull())
    setHeader2HttpPost2(doc[PARAM_HTTP_POST2_HEADER2]);

  if (!doc[PARAM_HTTP_GET_TARGET].isNull())
    setTargetHttpGet(doc[PARAM_HTTP_GET_TARGET]);
  if (!doc[PARAM_HTTP_GET_HEADER1].isNull())
    setHeader1HttpGet(doc[PARAM_HTTP_GET_HEADER1]);
  if (!doc[PARAM_HTTP_GET_HEADER2].isNull())
    setHeader2HttpGet(doc[PARAM_HTTP_GET_HEADER2]);

  if (!doc[PARAM_INFLUXDB2_TARGET].isNull())
    setTargetInfluxDB2(doc[PARAM_INFLUXDB2_TARGET]);
  if (!doc[PARAM_INFLUXDB2_ORG].isNull())
    setOrgInfluxDB2(doc[PARAM_INFLUXDB2_ORG]);
  if (!doc[PARAM_INFLUXDB2_BUCKET].isNull())
    setBucketInfluxDB2(doc[PARAM_INFLUXDB2_BUCKET]);
  if (!doc[PARAM_INFLUXDB2_TOKEN].isNull())
    setTokenInfluxDB2(doc[PARAM_INFLUXDB2_TOKEN]);

  if (!doc[PARAM_MQTT_TARGET].isNull()) setTargetMqtt(doc[PARAM_MQTT_TARGET]);
  if (!doc[PARAM_MQTT_PORT].isNull())
    setPortMqtt(doc[PARAM_MQTT_PORT].as<int>());
  if (!doc[PARAM_MQTT_USER].isNull()) setUserMqtt(doc[PARAM_MQTT_USER]);
  if (!doc[PARAM_MQTT_PASS].isNull()) setPassMqtt(doc[PARAM_MQTT_PASS]);

  if (!doc[PARAM_PUSH_TIMEOUT].isNull())
    setPushTimeout(doc[PARAM_PUSH_TIMEOUT].as<int>());

  _saveNeeded = true;
}

void BaseConfig::createJsonBase(JsonObject& doc) const {
#if LOG_LEVEL == 6
  Log.verbose(F("CFG : Create json (base)." CR));
#endif
  doc[PARAM_ID] = getID();
  doc[PARAM_TEMP_FORMAT] = String(getTempFormat());
  doc[PARAM_TEMP_UNIT] = String(getTempFormat());
  doc[PARAM_DARK_MODE] = getDarkMode();
  doc[PARAM_CORS_ALLOWED] = getCorsAllowed();
  // doc[PARAM_ADMIN_USER] = getAdminUser();
  doc[PARAM_ADMIN_PASS] = getAdminPass();
  doc[PARAM_LOCALE] = getLocale();
}

void BaseConfig::parseJsonBase(JsonObject& doc) {
#if LOG_LEVEL == 6
  Log.verbose(F("CFG : Parsing json (base)." CR));
#endif

  // Dont parse ID since this is always set based on device ID.

  if (!doc[PARAM_TEMP_FORMAT].isNull()) {
    String s = doc[PARAM_TEMP_FORMAT];
    setTempFormat(s.charAt(0));
  }
  if (!doc[PARAM_TEMP_UNIT].isNull()) {
    String s = doc[PARAM_TEMP_UNIT];
    setTempFormat(s.charAt(0));
  }

  if (!doc[PARAM_DARK_MODE].isNull())
    setDarkMode(doc[PARAM_DARK_MODE].as<bool>());

  if (!doc[PARAM_CORS_ALLOWED].isNull())
    setCorsAllowed(doc[PARAM_CORS_ALLOWED].as<bool>());

  // if (!doc[PARAM_ADMIN_USER].isNull())
  //   setAdminUser(doc[PARAM_ADMIN_USER]);
  if (!doc[PARAM_ADMIN_PASS].isNull()) setAdminPass(doc[PARAM_ADMIN_PASS]);

  if (!doc[PARAM_LOCALE].isNull()) setLocale(doc[PARAM_LOCALE]);

  _saveNeeded = true;
}

bool BaseConfig::saveFile() {
  if (!_saveNeeded) {
#if LOG_LEVEL == 6
    Log.verbose(F("CFG : Skipping save, not needed." CR));
#endif
    return true;
  }

  File configFile = LittleFS.open(_fileName.c_str(), "w");

  if (!configFile) {
    Log.error(F("CFG : Failed to open file %s for save." CR),
              _fileName.c_str());
    return false;
  }

  JsonDocument doc;
  JsonObject obj = doc.to<JsonObject>();
  createJson(obj);
#if LOG_LEVEL == 6
  serializeJson(doc, EspSerial);
  EspSerial.print(CR);
#endif
  serializeJson(doc, configFile);
  configFile.flush();
  configFile.close();
  _saveNeeded = false;
  Log.notice(F("CFG : Configuration saved." CR));

#if !defined(ESP8266)
  if (strlen(getWifiSSID(0)) > 0 && strlen(getWifiPass(0)) > 0) {
    setPreference("ssid", getWifiSSID(0), "espfwk");
    setPreference("pass", getWifiPass(0), "espfwk");
    Log.notice(F("CFG : Stored wifi settings in EEPROM as backup." CR));
  }
#endif

  return true;
}

bool BaseConfig::loadFile() {
#if LOG_LEVEL == 6
  Log.verbose(F("CFG : Loading configuration from file." CR));
#endif

  if (!LittleFS.exists(_fileName.c_str())) {
    Log.error(F("CFG : Configuration file %s does not exist." CR),
              _fileName.c_str());
    getWifiPreference();
    return false;
  }

  File configFile = LittleFS.open(_fileName.c_str(), "r");

  if (!configFile) {
    Log.error(F("CFG : Failed to open %s." CR), _fileName.c_str());
    getWifiPreference();
    return false;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, configFile);
#if LOG_LEVEL == 6
  serializeJson(doc, EspSerial);
  EspSerial.print(CR);
#endif
  configFile.close();

  if (err) {
    Log.error(F("CFG : Failed to parse file, Err: %s." CR), err.c_str());
    getWifiPreference();
    return false;
  }

  JsonObject obj = doc.as<JsonObject>();
  parseJson(obj);
  Log.notice(F("CFG : Configuration file loaded." CR));

  if (strlen(getWifiSSID(0)) == 0) {
    getWifiPreference();
  }

  return true;
}

void BaseConfig::getWifiPreference() {
#if !defined(ESP8266)
  String ssid = getPreference("ssid", "espfwk");
  String pass = getPreference("pass", "espfwk");
  if (!ssid.length()) return;
  setWifiSSID(ssid, 0);
  setWifiPass(pass, 0);
  Log.notice(F("CFG : Using wifi settings from EEPROM." CR));
#endif
}

void BaseConfig::formatFileSystem() {
#if LOG_LEVEL == 6
  Log.verbose(F("CFG : Formating filesystem." CR));
#endif
  LittleFS.format();
}

void BaseConfig::checkFileSystem() const {
#if LOG_LEVEL == 6
  Log.verbose(F("CFG : Checking if filesystem is valid." CR));
#endif
#ifdef ESP8266
  if (LittleFS.begin()) {
#if LOG_LEVEL == 6
    Log.verbose(F("CFG : Filesystem mounted." CR));
#endif
  } else {
    Log.error(F("CFG : Unable to mount file system, formatting..." CR));
    LittleFS.format();
    LittleFS.begin();
  }
#else
  if (LittleFS.begin(true)) {
#if LOG_LEVEL == 6
    Log.verbose(F("CFG : Filesystem mounted." CR));
#endif
  } else {
    Log.error(F("CFG : Unable to mount/format file system..." CR));
  }
#endif
}

bool BaseConfig::saveFileWifiOnly() {
  File configFile = LittleFS.open(_fileName, "w");

  if (!configFile) {
    writeErrorLog("CFG : Failed to save configuration.");
    return false;
  }

  JsonDocument doc;

  doc[PARAM_SSID] = getWifiSSID(0);
  doc[PARAM_PASS] = getWifiPass(0);
  doc[PARAM_SSID2] = getWifiSSID(1);
  doc[PARAM_PASS2] = getWifiPass(1);

  serializeJson(doc, configFile);
  configFile.flush();
  configFile.close();

  _saveNeeded = false;
  Log.notice(F("CFG : WIFI configuration saved to %s." CR), _fileName.c_str());
  return true;
}

// Erases everything that is stored on the device, also the wifi. The device
// must be restarted afterwards, nothing can be saved until then.
bool BaseConfig::eraseStorage() {
  Log.notice(F("CFG : Erasing the file system and all stored settings." CR));
  _saveNeeded = false;
  LittleFS.end();

#if defined(ESP8266)
  // The SDK has its own copy of the wifi settings
  bool fs = LittleFS.format();
  bool settings = ESP.eraseConfig();
#else
  // Formatting would leave the old data (passwords, private key) in the flash
  const esp_partition_t* part = esp_partition_find_first(
      ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, NULL);
  bool fs = part && esp_partition_erase_range(part, 0, part->size) == ESP_OK;
  // The backup of the wifi settings and the copy that the wifi driver has
  bool settings = nvs_flash_erase() == ESP_OK;
#endif

  if (!fs || !settings) {
    Log.error(F("CFG : Failed to erase, file system %d, settings %d." CR), fs,
              settings);
  }
  return fs && settings;
}

#ifndef ESP8266
void BaseConfig::setPreference(const char* key, const char* value,
                               const char* nameSpace) {
  Preferences p;
  p.begin(nameSpace, false);
  p.putString(key, String(value));
  p.end();
}

String BaseConfig::getPreference(const char* key, const char* nameSpace) {
  Preferences p;
  p.begin(nameSpace, true);
  String s = p.getString(key);
  p.end();
  return s;
}
#endif

// EOF
