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
#ifndef SRC_CABUNDLE_HPP_
#define SRC_CABUNDLE_HPP_

#ifndef ESPFWK_DISABLE_WIFI

#include <WiFiClientSecure.h>

// Checks the certificate of the servers the device connects to (push and ota)
// against the root certificates in a file on LittleFS or in the firmware. The
// file has the format of the ESP-IDF certificate bundle (gen_crt_bundle.py), but
// it is searched where it is stored. The function in Arduino
// (setCACertBundle) needs the complete bundle in memory and also links a 69 kb
// bundle into the firmware.
//
// Only for ESP32 with Arduino 3.x, on all others the certificate is not
// checked.
#if !defined(ESP8266) && ESP_ARDUINO_VERSION_MAJOR >= 3
#define ESPFWK_CA_BUNDLE
constexpr auto CA_BUNDLE_FILENAME = "/ca_bundle.bin";
// Certificates added by the user (PEM), for servers that are not signed by a
// public CA. Either the CA certificate or the self-signed server certificate.
constexpr auto CA_CUSTOM_FILENAME = "/ca_custom.crt";

/** Servers are validated if there is a bundle, a custom certificate or both. */
bool hasCaBundle();
bool hasCaCustom();

/**
 * Bundle that is a part of the firmware, used when there is no bundle on the
 * file system. Not set by default. The data is not copied and must stay valid,
 * nullptr stops using it.
 */
void setEmbeddedCaBundle(const uint8_t* data, size_t size);
bool hasEmbeddedCaBundle();
#endif

class SecureClient : public WiFiClientSecure {
 public:
#if !defined(ESP8266)
  // The default is 120 seconds, a server that doesn't answer would keep the
  // device awake
  SecureClient() { setHandshakeTimeout(10); }
#endif

  /**
   * Call before each connection. With a bundle or a custom certificate on the
   * file system, or an embedded bundle, the server must have a valid
   * certificate or the connection fails, also if the files are damaged. Without
   * them all certificates are accepted.
   */
  void setupValidation();
};

#endif  // !ESPFWK_DISABLE_WIFI

#endif  // SRC_CABUNDLE_HPP_

// EOF
