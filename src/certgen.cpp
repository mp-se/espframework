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
#include <certgen.hpp>

#if defined(ESPFWK_PSYCHIC_SSL)

#include <LittleFS.h>
#include <mbedtls/bignum.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/ecp.h>
#include <mbedtls/entropy.h>
#include <mbedtls/oid.h>
#include <mbedtls/pk.h>
#include <mbedtls/version.h>
#include <mbedtls/x509_crt.h>

#include <log.hpp>

namespace {

constexpr auto CERT_FILE = "/server.crt";
constexpr auto KEY_FILE = "/server.key";

// There is no clock when the device starts the first time so the validity is
// a fixed long period. The browser will warn anyway since it is self signed.
// The start must be before 2019-07-01: Apple only accepts 825 days for later
// certificates, and otherwise calls it "not standards compliant".
constexpr auto CERT_NOT_BEFORE = "20190101000000";
constexpr auto CERT_NOT_AFTER = "20490101000000";

constexpr size_t PEM_BUFFER_SIZE = 1536;

// Free memory (largest block) needed to check a certificate
constexpr uint32_t CHECK_MIN_HEAP = 40000;

// All mbedtls objects are kept on the heap to keep the stack usage low.
struct CertContext {
  mbedtls_entropy_context entropy;
  mbedtls_ctr_drbg_context drbg;
  mbedtls_pk_context key;
  mbedtls_x509write_cert crt;
  mbedtls_mpi serial;
  mbedtls_x509_crt parsedCrt;

  CertContext() {
    mbedtls_x509_crt_init(&parsedCrt);
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&drbg);
    mbedtls_pk_init(&key);
    mbedtls_x509write_crt_init(&crt);
    mbedtls_mpi_init(&serial);
  }

  ~CertContext() {
    mbedtls_x509_crt_free(&parsedCrt);
    mbedtls_mpi_free(&serial);
    mbedtls_x509write_crt_free(&crt);
    mbedtls_pk_free(&key);
    mbedtls_ctr_drbg_free(&drbg);
    mbedtls_entropy_free(&entropy);
  }
};

enum class CertState { valid, damaged, unknown };

// Reads a file into a zero terminated buffer, the caller must free it. Returns
// nullptr if there is not enough memory or the file cannot be read.
char* readFile(const char* path, size_t& len) {
  File f = LittleFS.open(path, "r");
  if (!f) return nullptr;
  len = f.size();
  char* data = static_cast<char*>(calloc(len + 1, 1));
  if (data && f.read(reinterpret_cast<uint8_t*>(data), len) != len) {
    free(data);
    data = nullptr;
  }
  f.close();
  return data;
}

// The web server does not look at the certificate until a browser connects, so
// a damaged file would give a server that starts but refuses every connection.
// Checks that both files can be parsed and that they belong together. The
// result is unknown if the check itself failed, for example out of memory.
CertState checkCertificate() {
  size_t certLen = 0, keyLen = 0;
  char* certPem = readFile(CERT_FILE, certLen);
  char* keyPem = readFile(KEY_FILE, keyLen);
  CertContext* ctx = new CertContext();
  CertState state = CertState::unknown;
  const char* pers = "espframework-check";
  int rc = 0;

  do {
    // Out of memory is often reported by mbedtls as a damaged file, so the
    // check is only done when there is enough. A good file must never be lost.
    if (!certPem || !keyPem || !ctx || ESP.getMaxAllocHeap() < CHECK_MIN_HEAP)
      break;

    rc = mbedtls_ctr_drbg_seed(&ctx->drbg, mbedtls_entropy_func, &ctx->entropy,
                               reinterpret_cast<const unsigned char*>(pers),
                               strlen(pers));
    if (rc) break;

    // The length must include the terminating zero for the PEM format. A
    // positive result means that a part of a certificate chain was skipped,
    // the web server accepts that.
    rc = mbedtls_x509_crt_parse(&ctx->parsedCrt,
                                reinterpret_cast<unsigned char*>(certPem),
                                certLen + 1);
    if (rc >= 0) {
#if MBEDTLS_VERSION_NUMBER >= 0x03000000
      rc = mbedtls_pk_parse_key(
          &ctx->key, reinterpret_cast<unsigned char*>(keyPem), keyLen + 1,
          nullptr, 0, mbedtls_ctr_drbg_random, &ctx->drbg);
      if (!rc)
        rc = mbedtls_pk_check_pair(&ctx->parsedCrt.pk, &ctx->key,
                                   mbedtls_ctr_drbg_random, &ctx->drbg);
#else
      rc = mbedtls_pk_parse_key(&ctx->key,
                                reinterpret_cast<unsigned char*>(keyPem),
                                keyLen + 1, nullptr, 0);
      if (!rc) rc = mbedtls_pk_check_pair(&ctx->parsedCrt.pk, &ctx->key);
#endif
    }

    state = rc ? CertState::damaged : CertState::valid;
  } while (false);

  if (rc) Log.warning(F("CERT: Check failed, mbedtls error -0x%04x." CR), -rc);

  // Wipe the private key from memory before releasing it
  if (keyPem) {
    memset(keyPem, 0, keyLen);
    free(keyPem);
  }
  free(certPem);
  delete ctx;
  return state;
}

bool writeFile(const char* path, const char* data) {
  File f = LittleFS.open(path, "w");
  if (!f) return false;
  size_t len = strlen(data);
  size_t written = f.write(reinterpret_cast<const uint8_t*>(data), len);
  f.close();
  return written == len;
}

// Subject alternative name with the mdns name and the access point address,
// mbedtls 2.x has no function for this so the extension is encoded by hand.
// The browsers ignore the common name if this extension is missing.
size_t buildSubjectAltName(const String& dnsName, uint8_t* buf, size_t size) {
  const uint8_t ip[4] = {192, 168, 4, 1};
  size_t dnsLen = dnsName.length();
  size_t payload = 2 + dnsLen + 2 + sizeof(ip);

  // Short form lengths only
  if (dnsLen > 100 || payload + 2 > size || payload > 127) return 0;

  size_t i = 0;
  buf[i++] = 0x30;  // SEQUENCE
  buf[i++] = static_cast<uint8_t>(payload);
  buf[i++] = 0x82;  // dNSName
  buf[i++] = static_cast<uint8_t>(dnsLen);
  memcpy(&buf[i], dnsName.c_str(), dnsLen);
  i += dnsLen;
  buf[i++] = 0x87;  // iPAddress
  buf[i++] = sizeof(ip);
  memcpy(&buf[i], ip, sizeof(ip));
  i += sizeof(ip);
  return i;
}

bool createCertificate(const char* mdnsName, const char* organization,
                       char* certPem, char* keyPem) {
  CertContext* ctx = new CertContext();
  if (!ctx) return false;

  bool ok = false;
  const char* pers = "espframework-cert";
  String host = String(mdnsName) + ".local";
  String subject = "CN=" + host + ",O=" + organization;
  uint8_t san[128];
  size_t sanLen = buildSubjectAltName(host, san, sizeof(san));
  int rc = 0;

  do {
    rc = mbedtls_ctr_drbg_seed(&ctx->drbg, mbedtls_entropy_func, &ctx->entropy,
                               reinterpret_cast<const unsigned char*>(pers),
                               strlen(pers));
    if (rc) break;

    rc = mbedtls_pk_setup(&ctx->key,
                          mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY));
    if (rc) break;

    Log.notice(F("CERT: Generating EC P-256 key." CR));
    rc = mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(ctx->key),
                             mbedtls_ctr_drbg_random, &ctx->drbg);
    if (rc) break;

#if MBEDTLS_VERSION_NUMBER >= 0x03000000
    // mbedtls 3.x takes the serial number as raw bytes
    unsigned char serialRaw[8];
    rc = mbedtls_ctr_drbg_random(&ctx->drbg, serialRaw, sizeof(serialRaw));
    if (rc) break;
    serialRaw[0] &= 0x7f;  // positive number
    serialRaw[0] |= 0x01;  // never zero
#else
    rc = mbedtls_mpi_fill_random(&ctx->serial, 8, mbedtls_ctr_drbg_random,
                                 &ctx->drbg);
    if (rc) break;
#endif

    mbedtls_x509write_crt_set_version(&ctx->crt, MBEDTLS_X509_CRT_VERSION_3);
    mbedtls_x509write_crt_set_md_alg(&ctx->crt, MBEDTLS_MD_SHA256);
    mbedtls_x509write_crt_set_subject_key(&ctx->crt, &ctx->key);
    mbedtls_x509write_crt_set_issuer_key(&ctx->crt, &ctx->key);

    rc = mbedtls_x509write_crt_set_subject_name(&ctx->crt, subject.c_str());
    if (rc) break;
    rc = mbedtls_x509write_crt_set_issuer_name(&ctx->crt, subject.c_str());
    if (rc) break;
#if MBEDTLS_VERSION_NUMBER >= 0x03000000
    rc = mbedtls_x509write_crt_set_serial_raw(&ctx->crt, serialRaw,
                                              sizeof(serialRaw));
#else
    rc = mbedtls_x509write_crt_set_serial(&ctx->crt, &ctx->serial);
#endif
    if (rc) break;
    rc = mbedtls_x509write_crt_set_validity(&ctx->crt, CERT_NOT_BEFORE,
                                            CERT_NOT_AFTER);
    if (rc) break;
    rc = mbedtls_x509write_crt_set_basic_constraints(&ctx->crt, 0, -1);
    if (rc) break;
    rc = mbedtls_x509write_crt_set_key_usage(&ctx->crt,
                                             MBEDTLS_X509_KU_DIGITAL_SIGNATURE);
    if (rc) break;

    if (sanLen) {
      rc = mbedtls_x509write_crt_set_extension(
          &ctx->crt, MBEDTLS_OID_SUBJECT_ALT_NAME,
          MBEDTLS_OID_SIZE(MBEDTLS_OID_SUBJECT_ALT_NAME), 0, san, sanLen);
      if (rc) break;
    }

    Log.notice(F("CERT: Signing certificate." CR));
    rc = mbedtls_x509write_crt_pem(
        &ctx->crt, reinterpret_cast<unsigned char*>(certPem), PEM_BUFFER_SIZE,
        mbedtls_ctr_drbg_random, &ctx->drbg);
    if (rc) break;

    rc = mbedtls_pk_write_key_pem(
        &ctx->key, reinterpret_cast<unsigned char*>(keyPem), PEM_BUFFER_SIZE);
    if (rc) break;

    ok = true;
  } while (false);

  if (!ok) Log.error(F("CERT: mbedtls error -0x%04x." CR), -rc);

  delete ctx;
  return ok;
}

}  // namespace

bool ensureServerCertificate(const char* mdnsName, const char* organization) {
  if (LittleFS.exists(CERT_FILE) && LittleFS.exists(KEY_FILE)) {
    switch (checkCertificate()) {
      case CertState::valid:
        Log.notice(F("CERT: Server certificate is valid." CR));
        return true;
      case CertState::unknown:
        Log.warning(F("CERT: Could not check the certificate, keeping it." CR));
        return true;
      case CertState::damaged:
        // The files are overwritten below. They are not removed first, without
        // them the web server would start without https if this fails.
        Log.error(F("CERT: Server certificate is damaged or does not match the "
                    "key, replacing it." CR));
        break;
    }
  }

  Log.notice(F("CERT: Creating a server certificate for %s." CR), mdnsName);
  uint32_t start = millis();

  char* certPem = static_cast<char*>(calloc(PEM_BUFFER_SIZE, 1));
  char* keyPem = static_cast<char*>(calloc(PEM_BUFFER_SIZE, 1));
  bool ok = false;

  if (certPem && keyPem &&
      createCertificate(mdnsName, organization, certPem, keyPem)) {
    ok = writeFile(KEY_FILE, keyPem) && writeFile(CERT_FILE, certPem);
    if (!ok) {
      Log.error(F("CERT: Failed to write the certificate files." CR));
      LittleFS.remove(KEY_FILE);
      LittleFS.remove(CERT_FILE);
    }
  } else {
    Log.error(F("CERT: Failed to create the certificate." CR));
  }

  // Wipe the private key from memory before releasing it
  if (keyPem) {
    memset(keyPem, 0, PEM_BUFFER_SIZE);
    free(keyPem);
  }
  free(certPem);

  // ArduinoLog reads 64 bit for %l and %u, %d takes a normal int
  Log.notice(F("CERT: Done ok=%s, took %d ms, free heap %d." CR),
             ok ? "yes" : "no", static_cast<int>(millis() - start),
             static_cast<int>(ESP.getFreeHeap()));
  return ok;
}

#endif  // ESPFWK_PSYCHIC_SSL

// EOF
