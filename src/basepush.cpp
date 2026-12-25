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

#if defined(ESP8266)
#include <ESP8266mDNS.h>
#else
#include <ESPmDNS.h>
#endif
#if !defined(ESPFWK_DISABLE_MQTT)
#include <MQTT.h>
#endif
#include <basepush.hpp>
#include <log.hpp>
#include <memory>
#include <utils.hpp>

void BasePush::probeMFLN(String serverPath) {
#if defined(ESP8266)
  // serverPath=: http:://servername:port/path
  int port = 443;                         // default SSL port
  String host = serverPath.substring(8);  // remove the prefix or the probe will
                                          // fail, it needs a pure host name.
  int idx = host.indexOf("/");
  if (idx != -1) host = host.substring(0, idx);

  idx =
      host.indexOf(":");  // If a server port is defined, lets extract that part
  if (idx != -1) {
    String p = host.substring(idx + 1);
    port = p.toInt();
    host = host.substring(0, idx);
  }

  Log.notice(F("PUSH: Probing server to max fragment %s:%d" CR), host.c_str(),
             port);
  if (_wifiSecure->probeMaxFragmentLength(host, port, 512)) {
    Log.notice(F("PUSH: Server supports smaller SSL buffer." CR));
    _wifiSecure->setBufferSizes(512, 512);
  }
#endif
}

void BasePush::sendInfluxDb2(String& payload, const char* target,
                             const char* org, const char* bucket,
                             const char* token) {
  Log.notice(F("PUSH: Sending values to influxdb2." CR));
  _lastResponseCode = 0;
  _lastSuccess = false;

  String serverPath = String(target) + "/api/v2/write?org=" + String(org) +
                      "&bucket=" + String(bucket);

#if LOG_LEVEL == 6
  Log.verbose(F("PUSH: url %s." CR), serverPath.c_str());
  Log.verbose(F("PUSH: data %s." CR), payload.c_str());
#endif

  String authHeader = "Token " + String(token);

  if (isSecure(target)) {
    Log.notice(F("PUSH: InfluxDB, SSL enabled without validation." CR));
    allocateSecure();
    _wifiSecure->setInsecure();
    probeMFLN(serverPath);
    _http->setTimeout(_config->getPushTimeout() * 1000);
    _http->begin(*_wifiSecure, serverPath);
  } else {
    _http->setTimeout(_config->getPushTimeout() * 1000);
    _http->begin(*_wifi, serverPath);
  }

  _http->addHeader(F("Authorization"), authHeader.c_str());
  _lastResponseCode = _http->POST(payload);

  if (_lastResponseCode == 204) {
    _lastSuccess = true;
    Log.notice(F("PUSH: InfluxDB2 push successful, response=%d" CR),
               _lastResponseCode);
  } else {
    Log.notice(F("PUSH: InfluxDB2 push failed, response=%d" CR),
               _lastResponseCode);
  }

  _http->end();

  if (isSecure(target)) {
    _wifiSecure->stop();
  } else {
    _wifi->stop();
  }

  tcp_cleanup();
}

void BasePush::addHttpHeader(String header) {
  // header=: Header: details

  if (!header.length()) return;

  int i = header.indexOf(":");
  if (i > 0) {
    String name = header.substring(0, i);
    String value = header.substring(i + 1);
    value.trim();
    // The value can be a token or password, so only show it in verbose builds
    Log.notice(F("PUSH: Adding header '%s'" CR), name.c_str());
#if LOG_LEVEL == 6
    Log.verbose(F("PUSH: Header value '%s'" CR), value.c_str());
#endif
    _http->addHeader(name, value);
  } else {
    Log.error(F("PUSH: Unable to set header, format is 'name: value'" CR));
  }
}

String BasePush::sendTcp(String& payload, const char* target) {
  Log.notice(F("PUSH: Sending values via TCP" CR));
  _lastResponseCode = 0;
  _lastSuccess = false;
  String response;

#if LOG_LEVEL == 6
  Log.verbose(F("PUSH: url %s." CR), target);
  Log.verbose(F("PUSH: json %s." CR), payload.c_str());
#endif

  String input(target);
  String host = input;
  int port = 80;

  int idx = input.indexOf(':');
  if (idx > 0) {
    host = input.substring(0, idx);
    port = input.substring(idx + 1).toInt();
  }

  Log.notice(F("PUSH: server %s, port %d" CR), host.c_str(), port);

  if (_wifi->connect(host.c_str(), port)) {
    _lastSuccess = true;
    _wifi->print(payload.c_str());

    int t = 2000;  // 2 seconds timeout

    while (!_wifi->available() && t--) {
      delay(1);
    }

    while (_wifi->available()) {
      response += static_cast<char>(_wifi->read());
    }

    _wifi->stop();
  } else {
    Log.error(F("PUSH: tcp send failed" CR));
    _lastResponseCode = -1;
  }

  tcp_cleanup();
  return response;
}

String BasePush::sendHttpPost(String& payload, const char* target,
                              const char* header1, const char* header2,
                              bool sendTcpFlag) {
  if (sendTcpFlag) {
    return sendTcp(payload, target);
  }

  Log.notice(F("PUSH: Sending values to HTTP post" CR));
  _lastResponseCode = 0;
  _lastSuccess = false;
  String response = "{}";

#if LOG_LEVEL == 6
  Log.verbose(F("PUSH: url %s." CR), target);
  Log.verbose(F("PUSH: json %s." CR), payload.c_str());
#endif

  if (isSecure(target)) {
    Log.notice(F("PUSH: HTTP, SSL enabled without validation." CR));
    allocateSecure();
    _wifiSecure->setInsecure();
    probeMFLN(target);
    _http->setTimeout(_config->getPushTimeout() * 1000);
    _http->begin(*_wifiSecure, target);
  } else {
    _http->setTimeout(_config->getPushTimeout() * 1000);
    _http->begin(*_wifi, target);
  }

  addHttpHeader(header1);
  addHttpHeader(header2);
  _lastResponseCode = _http->POST(payload);

  if (_lastResponseCode == 200) {
    _lastSuccess = true;
    Log.notice(F("PUSH: HTTP post successful, response=%d" CR),
               _lastResponseCode);
    if (isSecure(target)) {
      response = _http->getString();
    } else {
      response = _http->getString();
    }
  } else {
    Log.error(F("PUSH: HTTP post failed, response=%d" CR), _lastResponseCode);
  }

  _http->end();

  if (isSecure(target)) {
    _wifiSecure->stop();
  } else {
    _wifi->stop();
  }

  tcp_cleanup();
  return response;
}

String BasePush::sendHttpGet(String& payload, const char* target,
                             const char* header1, const char* header2) {
  Log.notice(F("PUSH: Sending values via HTTP get" CR));
  _lastResponseCode = 0;
  _lastSuccess = false;
  String response = "{}";

  String url = String(target) + payload;

#if LOG_LEVEL == 6
  Log.verbose(F("PUSH: url %s." CR), url.c_str());
#endif

  if (isSecure(target)) {
    Log.notice(F("PUSH: HTTP, SSL enabled without validation." CR));
    allocateSecure();
    _wifiSecure->setInsecure();
    probeMFLN(target);
    _http->setTimeout(_config->getPushTimeout() * 1000);
    _http->begin(*_wifiSecure, url);
  } else {
    _http->setTimeout(_config->getPushTimeout() * 1000);
    _http->begin(*_wifi, url);
  }

  addHttpHeader(header1);
  addHttpHeader(header2);
  _lastResponseCode = _http->GET();

  if (_lastResponseCode == 200) {
    _lastSuccess = true;
    Log.notice(F("PUSH: HTTP get successful, response=%d" CR),
               _lastResponseCode);
    response = _http->getString();
  } else {
    Log.error(F("PUSH: HTTP get failed, response=%d" CR), _lastResponseCode);
  }

  _http->end();

  if (isSecure(target)) {
    _wifiSecure->stop();
  } else {
    _wifi->stop();
  }

  tcp_cleanup();
  return response;
}

void BasePush::sendMqtt(String& payload, const char* target, int port,
                        const char* user, const char* pass) {
  // payload=: topic1,data1|topic2,data2|...
#if !defined(ESPFWK_DISABLE_MQTT)
  Log.notice(F("PUSH: Sending values to mqtt." CR));
  _lastResponseCode = 0;
  _lastSuccess = false;

  std::unique_ptr<MQTTClient> mqtt;
  mqtt.reset(new MQTTClient(512));

  if (port > 8000) {
    Log.notice(F("PUSH: MQTT, SSL enabled without validation." CR));
    allocateSecure();
    _wifiSecure->setInsecure();

#if defined(ESP8266)
    if (_wifiSecure->probeMaxFragmentLength(target, port, 512)) {
      Log.notice(F("PUSH: MQTT server supports smaller SSL buffer." CR));
      _wifiSecure->setBufferSizes(512, 512);
    }
#endif

    mqtt->setTimeout(_config->getPushTimeout() * 1000);
    mqtt->begin(target, port, *_wifiSecure);
  } else {
    mqtt->setTimeout(_config->getPushTimeout() * 1000);
    mqtt->begin(target, port, *_wifi);
  }

  if (!mqtt->connect(_config->getMDNS(), user, pass)) {
    _lastResponseCode = mqtt->lastError();
    Log.error(F("PUSH: MQTT connect failed with error %d" CR),
              _lastResponseCode);
    mqtt->disconnect();

    if (port > 8000) {
      _wifiSecure->stop();
    } else {
      _wifi->stop();
    }

    tcp_cleanup();
    return;
  }

#if LOG_LEVEL == 6
  Log.verbose(F("PUSH: url %s." CR), target);
  Log.verbose(F("PUSH: data %s." CR), payload.c_str());
#endif

  int lines = payload.length() ? 1 : 0;
  // Find out how many lines are in the document. Each line is one
  // topic/message. | is used as new line.
  for (unsigned int i = 0; i + 1 < payload.length(); i++) {
    if (payload.charAt(i) == '|') lines++;
  }

  int index = 0;
  while (lines) {
    int next = payload.indexOf('|', index);
    String line = payload.substring(index, next);

    // Each line equals one topic post, format is <topic>:<value>
    String topic = line.substring(0, line.indexOf(":"));
    String value = line.substring(line.indexOf(":") + 1);
#if LOG_LEVEL == 6
    Log.verbose(F("PUSH: topic '%s', value '%s'." CR), topic.c_str(),
                value.c_str());
#endif
    if (mqtt->publish(topic, value, false, 0)) {
      _lastSuccess = true;
      Log.notice(F("PUSH: MQTT publish successful on %s" CR), topic.c_str());
      _lastResponseCode = 0;
    } else {
      _lastResponseCode = mqtt->lastError();
      Log.error(F("PUSH: MQTT publish failed on %s with error %d" CR),
                topic.c_str(), mqtt->lastError());
    }

    index = next + 1;
    lines--;
  }

  mqtt->disconnect();

  if (port > 8000) {
    _wifiSecure->stop();
  } else {
    _wifi->stop();
  }

  tcp_cleanup();
#endif  // ESPFWK_DISABLE_MQTT
}

bool BasePush::sendHttpPost(String& payload) {
  sendHttpPost(payload, _config->getTargetHttpPost(),
               _config->getHeader1HttpPost(), _config->getHeader2HttpPost(),
               _config->getTcpHttpPost());
  return _lastSuccess;
}

bool BasePush::sendHttpPost2(String& payload) {
  sendHttpPost(payload, _config->getTargetHttpPost2(),
               _config->getHeader1HttpPost2(), _config->getHeader2HttpPost2());
  return _lastSuccess;
}

bool BasePush::sendHttpGet(String& payload) {
  sendHttpGet(payload, _config->getTargetHttpGet(),
              _config->getHeader1HttpGet(), _config->getHeader2HttpGet());
  return _lastSuccess;
}

bool BasePush::sendInfluxDb2(String& payload) {
  sendInfluxDb2(payload, _config->getTargetInfluxDB2(),
                _config->getOrgInfluxDB2(), _config->getBucketInfluxDB2(),
                _config->getTokenInfluxDB2());
  return _lastSuccess;
}

bool BasePush::sendMqtt(String& payload) {
  sendMqtt(payload, _config->getTargetMqtt(), _config->getPortMqtt(),
           _config->getUserMqtt(), _config->getPassMqtt());
  return _lastSuccess;
}

#endif  // !ESPFWK_DISABLE_WIFI

// EOF
