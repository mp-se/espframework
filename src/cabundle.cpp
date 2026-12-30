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

#include <cabundle.hpp>
#include <log.hpp>

#if defined(ESPFWK_CA_BUNDLE)

#include <LittleFS.h>
#include <mbedtls/md.h>
#include <mbedtls/pk.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <new>

// Format of the bundle (little endian): a list with the offset (uint32) of each
// certificate, then for each certificate the length of the subject and the
// public key (uint16) followed by both in DER format. Sorted by subject.
constexpr size_t CERT_HEADER_SIZE = 4;
constexpr size_t MAX_CERTS = 500;
constexpr size_t MAX_NAME_LEN = 1024;
constexpr size_t MAX_KEY_LEN = 1024;

constexpr size_t MAX_CUSTOM_SIZE = 8192;

bool hasCaBundle() { return LittleFS.exists(CA_BUNDLE_FILENAME); }

bool hasCaCustom() { return LittleFS.exists(CA_CUSTOM_FILENAME); }

namespace {
const uint8_t* embeddedBundle = nullptr;
size_t embeddedSize = 0;
}  // namespace

void setEmbeddedCaBundle(const uint8_t* data, size_t size) {
  embeddedBundle = size > 0 ? data : nullptr;
  embeddedSize = embeddedBundle != nullptr ? size : 0;
}

bool hasEmbeddedCaBundle() { return embeddedBundle != nullptr; }

namespace {

class CaBundle {
 private:
  File _file;
  bool _embedded = false;
  uint32_t _count = 0;
  std::unique_ptr<uint8_t[]> _buf;
  size_t _nameLen = 0;
  size_t _keyLen = 0;

  bool read(uint32_t pos, uint8_t* data, size_t len) {
    if (_embedded) {
      if (pos > embeddedSize || len > embeddedSize - pos) return false;
      memcpy(data, embeddedBundle + pos, len);
      return true;
    }
    return _file.seek(pos) && _file.read(data, len) == len;
  }

 public:
  bool open() {
    // A damaged file is an error, the embedded bundle is not used instead
    _embedded = !hasCaBundle() && hasEmbeddedCaBundle();
    if (!_embedded) _file = LittleFS.open(CA_BUNDLE_FILENAME, "r");
    uint32_t first = 0;
    if ((!_embedded && !_file) ||
        !read(0, reinterpret_cast<uint8_t*>(&first), sizeof(first)))
      return false;

    // The first certificate is stored directly after the list of offsets
    _count = first / sizeof(uint32_t);
    if (first % sizeof(uint32_t) || _count == 0 || _count > MAX_CERTS)
      return false;

    _buf.reset(new (std::nothrow) uint8_t[MAX_NAME_LEN + MAX_KEY_LEN]);
    return _buf != nullptr;
  }

  uint32_t count() const { return _count; }

  // Reads the subject and the public key of one certificate
  bool load(uint32_t index) {
    uint32_t pos = 0;
    uint16_t len[2];
    static_assert(sizeof(len) == CERT_HEADER_SIZE, "Wrong header size");

    if (!read(index * sizeof(pos), reinterpret_cast<uint8_t*>(&pos),
              sizeof(pos)) ||
        !read(pos, reinterpret_cast<uint8_t*>(len), sizeof(len)))
      return false;

    _nameLen = len[0];
    _keyLen = len[1];
    if (_nameLen == 0 || _nameLen > MAX_NAME_LEN || _keyLen == 0 ||
        _keyLen > MAX_KEY_LEN)
      return false;
    return read(pos + CERT_HEADER_SIZE, _buf.get(), _nameLen + _keyLen);
  }

  // Order of the loaded subject compared to the name
  int compare(const mbedtls_x509_buf& name) const {
    int res = memcmp(_buf.get(), name.p, std::min(_nameLen, name.len));
    if (res != 0) return res;
    return _nameLen == name.len ? 0 : (_nameLen < name.len ? -1 : 1);
  }

  const uint8_t* key() const { return _buf.get() + _nameLen; }
  size_t keyLen() const { return _keyLen; }
};

typedef bool (*KeyCheck)(const mbedtls_x509_crt* crt, const uint8_t* key,
                         size_t len);

// Searches for the subject and runs the check on its public key, there can be
// more than one certificate with the same subject.
bool searchBundle(CaBundle* bundle, const mbedtls_x509_buf& subject,
                  KeyCheck check, const mbedtls_x509_crt* crt) {
  uint32_t start = 0, end = bundle->count();

  while (start < end) {
    uint32_t middle = (start + end) / 2;
    if (!bundle->load(middle)) {
      Log.error(F("CERT: The certificate bundle is damaged." CR));
      return false;
    }
    if (bundle->compare(subject) < 0)
      start = middle + 1;
    else
      end = middle;
  }

  for (; start < bundle->count(); start++) {
    if (!bundle->load(start) || bundle->compare(subject) != 0) return false;
    if (check(crt, bundle->key(), bundle->keyLen())) return true;
  }
  return false;
}

// The certificate is one of the trusted ones. Servers can send a root that is
// also signed by an older root, which does not have to be in the bundle.
bool isSameKey(const mbedtls_x509_crt* crt, const uint8_t* key, size_t len) {
  return crt->pk_raw.len == len && memcmp(crt->pk_raw.p, key, len) == 0;
}

// The certificate is signed with the key
bool isSignedBy(const mbedtls_x509_crt* crt, const uint8_t* key, size_t len) {
  const mbedtls_md_info_t* md =
      mbedtls_md_info_from_type(crt->MBEDTLS_PRIVATE(sig_md));
  uint8_t hash[MBEDTLS_MD_MAX_SIZE];
  if (md == nullptr || mbedtls_md(md, crt->tbs.p, crt->tbs.len, hash) != 0)
    return false;

  mbedtls_pk_context pk;
  mbedtls_pk_init(&pk);
  bool valid =
      mbedtls_pk_parse_public_key(&pk, key, len) == 0 &&
      mbedtls_pk_can_do(&pk, crt->MBEDTLS_PRIVATE(sig_pk)) &&
      mbedtls_pk_verify_ext(
          crt->MBEDTLS_PRIVATE(sig_pk), crt->MBEDTLS_PRIVATE(sig_opts), &pk,
          crt->MBEDTLS_PRIVATE(sig_md), hash, mbedtls_md_get_size(md),
          crt->MBEDTLS_PRIVATE(sig).p, crt->MBEDTLS_PRIVATE(sig).len) == 0;
  mbedtls_pk_free(&pk);
  return valid;
}

// The certificate is one of the custom ones, or signed by one that is a CA
bool checkCustom(const mbedtls_x509_crt* crt) {
  File file = LittleFS.open(CA_CUSTOM_FILENAME, "r");
  size_t size = file ? file.size() : 0;
  std::unique_ptr<uint8_t[]> buf;

  if (size > 0 && size <= MAX_CUSTOM_SIZE)
    buf.reset(new (std::nothrow) uint8_t[size + 1]);
  if (buf == nullptr || file.read(buf.get(), size) != size) {
    Log.error(F("CERT: Unable to read the custom certificate." CR));
    return false;
  }
  buf[size] = 0;  // The PEM parser requires a terminated string

  mbedtls_x509_crt chain;
  mbedtls_x509_crt_init(&chain);
  if (mbedtls_x509_crt_parse(&chain, buf.get(), size + 1) != 0)
    Log.error(F("CERT: The custom certificate is damaged." CR));

  bool trusted = false;
  for (const mbedtls_x509_crt* ca = &chain;
       ca != nullptr && ca->raw.p != nullptr && !trusted; ca = ca->next) {
    trusted = (ca->raw.len == crt->raw.len &&
               memcmp(ca->raw.p, crt->raw.p, crt->raw.len) == 0) ||
              (ca->MBEDTLS_PRIVATE(ca_istrue) &&
               ca->subject_raw.len == crt->issuer_raw.len &&
               memcmp(ca->subject_raw.p, crt->issuer_raw.p,
                      crt->issuer_raw.len) == 0 &&
               isSignedBy(crt, ca->pk_raw.p, ca->pk_raw.len));
  }
  mbedtls_x509_crt_free(&chain);
  return trusted;
}

bool checkBundle(const mbedtls_x509_crt* crt) {
  CaBundle bundle;

  if (!bundle.open()) {
    Log.error(F("CERT: Unable to read the certificate bundle." CR));
    return false;
  }
  return searchBundle(&bundle, crt->issuer_raw, isSignedBy, crt) ||
         searchBundle(&bundle, crt->subject_raw, isSameKey, crt);
}

// Called by mbedTLS for each certificate in the chain, the server certificate
// has depth 0. mbedTLS has checked the chain and the host name, only the link
// from the last certificate to a trusted root is missing. The connection fails
// if any flag is left.
int verifyCertificate(void*, mbedtls_x509_crt* crt, int depth,
                      uint32_t* flags) {
  // A trusted certificate can have an old signature algorithm
  if ((*flags & ~MBEDTLS_X509_BADCERT_BAD_MD) ==
      MBEDTLS_X509_BADCERT_NOT_TRUSTED) {
    if ((hasCaCustom() && checkCustom(crt)) ||
        ((hasCaBundle() || hasEmbeddedCaBundle()) && checkBundle(crt)))
      *flags = 0;
  }

  if (*flags & MBEDTLS_X509_BADCERT_CN_MISMATCH) {
    Log.error(F("CERT: Server certificate is for another host name." CR));
  }
  if (*flags & ~MBEDTLS_X509_BADCERT_CN_MISMATCH) {
    Log.error(
        F("CERT: Server certificate is not trusted, depth %d, flags %d." CR),
        depth, static_cast<int>(*flags));
  }
  return 0;
}

esp_err_t attachBundle(void* conf) {
  // mbedTLS needs a list of trusted certificates, an empty one makes it leave
  // the decision to the callback
  static mbedtls_x509_crt empty;
  mbedtls_x509_crt_init(&empty);

  mbedtls_ssl_config* config = static_cast<mbedtls_ssl_config*>(conf);
  mbedtls_ssl_conf_authmode(config, MBEDTLS_SSL_VERIFY_REQUIRED);
  mbedtls_ssl_conf_ca_chain(config, &empty, nullptr);
  mbedtls_ssl_conf_verify(config, verifyCertificate, nullptr);
  return ESP_OK;
}

}  // namespace

void SecureClient::setupValidation() {
  if (!hasCaBundle() && !hasCaCustom() && !hasEmbeddedCaBundle()) {
    Log.notice(
        F("CERT: No certificates installed, server is not validated." CR));
    setInsecure();
    return;
  }

  Log.notice(F("CERT: Server certificate will be validated." CR));
  _use_insecure = false;
  _CA_cert = nullptr;
  _use_ca_bundle = true;
  sslclient->bundle_attach_cb = &attachBundle;
}

#else

void SecureClient::setupValidation() {
  Log.notice(F("CERT: The server is not validated." CR));
  setInsecure();
}

#endif  // ESPFWK_CA_BUNDLE

#endif  // !ESPFWK_DISABLE_WIFI

// EOF
