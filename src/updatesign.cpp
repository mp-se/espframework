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

#include <cstring>
#include <log.hpp>
#include <memory>
#include <vector>

namespace {

bool unsignedAllowed = false;

// Accepts a signature from any of the keys, without keys nothing is accepted
class MultiKeyVerifier : public UpdaterVerifyClass {
 private:
  std::vector<std::unique_ptr<UpdaterECDSAVerifier>> _keys;

 public:
  void add(const uint8_t* pem, size_t length) {
    _keys.emplace_back(new UpdaterECDSAVerifier(pem, length, HASH_SHA256));
  }
  size_t count() const { return _keys.size(); }

  bool verify(SHA2Builder* hash, const void* signature,
              size_t signatureLen) override {
    if (unsignedAllowed) {
      Log.warning(F("UPD : Signature is not checked for this update." CR));
      return true;
    }
    for (auto& key : _keys) {
      if (key->verify(hash, signature, signatureLen)) return true;
    }
    return false;
  }
  int getHashType() const override { return HASH_SHA256; }
};

// The Update class keeps a pointer to the verifier, so it must live as long as
// the program does.
MultiKeyVerifier* verifier = nullptr;

}  // namespace

bool installUpdateSignature(const uint8_t* publicKeyPem, size_t length) {
  if (verifier) return true;

  verifier = new MultiKeyVerifier();

  // The parser reads the first key it finds and requires the terminator that is
  // last in the data
  if (publicKeyPem != nullptr && length > 0 && publicKeyPem[length - 1] == 0) {
    const char* start = reinterpret_cast<const char*>(publicKeyPem);
    const char* end = start + length;
    const char* key = start;
    while ((key = strstr(key, "-----BEGIN PUBLIC KEY-----")) != nullptr) {
      verifier->add(reinterpret_cast<const uint8_t*>(key), end - key);
      key++;
    }
  }

  // Also without keys, otherwise unsigned images would be accepted
  if (!Update.installSignature(verifier)) {
    Log.error(F("UPD : Failed to install the update signature check." CR));
    delete verifier;
    verifier = nullptr;
    return false;
  }

  if (verifier->count() == 0) {
    Log.error(F("UPD : No public key, updates are not accepted." CR));
    return false;
  }

  Log.notice(F("UPD : Firmware updates must be signed, %d key(s)." CR),
             static_cast<int>(verifier->count()));
  return true;
}

void allowUnsignedUpdate(bool allow) { unsignedAllowed = allow; }

#endif  // UPDATE_SIGN

// EOF
