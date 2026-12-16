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
#include <updatesign.hpp>

#if defined(UPDATE_SIGN) && !defined(ESP8266)

#include <Update.h>
#include <Updater_Signing.h>
#include <log.hpp>

// The Update class keeps a pointer to the verifier, so it must live as long as
// the program does.
static UpdaterECDSAVerifier* verifier = nullptr;

bool installUpdateSignature(const uint8_t* publicKeyPem, size_t length) {
  if (verifier) return true;

  if (publicKeyPem == nullptr || length == 0) {
    Log.error(F("UPD : No public key, updates are not accepted." CR));
    return false;
  }

  verifier = new UpdaterECDSAVerifier(publicKeyPem, length, HASH_SHA256);

  if (!Update.installSignature(verifier)) {
    Log.error(F("UPD : Failed to install the update signature check." CR));
    delete verifier;
    verifier = nullptr;
    return false;
  }

  Log.notice(F("UPD : Firmware updates must be signed." CR));
  return true;
}

#endif  // UPDATE_SIGN

// EOF
