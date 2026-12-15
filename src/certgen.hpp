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
#ifndef SRC_CERTGEN_HPP_
#define SRC_CERTGEN_HPP_

// Creates the self signed server certificate that the Psychic web server uses
// (/server.crt and /server.key on LittleFS). Only built together with the SSL
// support of the web server.
#if defined(ESPFWK_PSYCHIC_SSL)

/**
 * Makes sure there is a certificate and a private key for the web server.
 * Does nothing if both files exist, otherwise a new EC P-256 key and a self
 * signed certificate is created (takes a few seconds on an ESP32C3).
 *
 * This is never called by the framework, the application decides if the
 * certificate should be created on the device or uploaded by the user.
 *
 * Must be called after wifi has been started, the hardware random number
 * generator is only a real random source when the radio is active.
 *
 * @param mdnsName mdns name of the device (without .local), used in the
 * certificate.
 * @param organization name used as organization in the certificate.
 * @return true if the files exist when the function returns.
 */
bool ensureServerCertificate(const char* mdnsName,
                             const char* organization = "espframework");

#endif  // ESPFWK_PSYCHIC_SSL

#endif  // SRC_CERTGEN_HPP_

// EOF
