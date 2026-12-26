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
#ifndef SRC_UPDATESIGN_HPP_
#define SRC_UPDATESIGN_HPP_

// Signature check for firmware updates (OTA download and firmware upload in the
// web server, both go through the Update class of Arduino-ESP32). Only built
// when the application defines UPDATE_SIGN (-D UPDATE_SIGN), which also
// enables the support in the Arduino Update library. Without it nothing is
// checked and unsigned images are accepted, which is what a user needs for a
// build of their own.
#if defined(UPDATE_SIGN) && !defined(ESP8266)

#include <stddef.h>
#include <stdint.h>

/**
 * Installs the public keys that signed images are checked against. The image
 * must have the signature appended (512 bytes, see tools/bin_signing.py in
 * Arduino-ESP32). The keys are EC P-256 public keys in PEM format, SHA-256.
 *
 * The data can contain several keys after each other, for example a release
 * key and a backup key. An image signed with any of them is accepted.
 *
 * Call once at startup before any update is started. The key data must be
 * zero terminated and the length must include the terminator (what
 * board_build.embed_txtfiles produces).
 *
 * @return false if there is no public key, then no update is accepted.
 */
bool installUpdateSignature(const uint8_t* publicKeyPem, size_t length);

/**
 * Accept the update that is running without checking the signature. Must be
 * turned off again when the update has ended. Not saved, a restart always turns
 * the check on.
 */
void allowUnsignedUpdate(bool allow);

#endif  // UPDATE_SIGN

#endif  // SRC_UPDATESIGN_HPP_

// EOF
