#include "TransportSecurityManager.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef ARDUINO
#include <mbedtls/sha256.h>
#endif

#include "CryptoRng.h"

namespace tankview {
namespace auth {

namespace {

void computeCertFingerprint(const uint8_t* data, size_t len, char outHex[65]) {
    outHex[0] = '\0';
    if (data == nullptr || len == 0U) {
        return;
    }
    uint8_t digest[32];
    memset(digest, 0, sizeof(digest));
#ifdef ARDUINO
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts_ret(&ctx, 0);
    mbedtls_sha256_update_ret(&ctx, data, len);
    mbedtls_sha256_finish_ret(&ctx, digest);
    mbedtls_sha256_free(&ctx);
#else
    // Deterministic non-crypto placeholder for host unit builds without mbedTLS linkage
    uint32_t acc = 0x811C9DC5UL;
    for (size_t i = 0U; i < len; ++i) {
        acc ^= data[i];
        acc *= 16777619UL;
        digest[i % 32U] ^= static_cast<uint8_t>(acc & 0xFFU);
    }
#endif
    for (size_t i = 0U; i < 32U; ++i) {
        snprintf(outHex + (i * 2U), 3U, "%02x", static_cast<unsigned>(digest[i]));
    }
    outHex[64] = '\0';
}

}  // namespace

TransportSecurityManager::TransportSecurityManager(storage::IKeyValueStore* kv,
                                                   bool allowIsolatedMockHttp)
    : kv_(kv),
      allowMockHttp_(allowIsolatedMockHttp),
      certPresent_(false),
      keyPresent_(false),
      mode_(allowIsolatedMockHttp ? TransportSecurityMode::TRANS_MOCK_ISOLATED_TEST
                                  : TransportSecurityMode::TRANS_TLS_REQUIRED_UNPROVISIONED),
      certFingerprint_{} {}

void TransportSecurityManager::evaluateProvisioningStatus() {
    certFingerprint_[0] = '\0';
    if (allowMockHttp_) {
        mode_ = TransportSecurityMode::TRANS_MOCK_ISOLATED_TEST;
        return;
    }
    certPresent_ = false;
    keyPresent_  = false;
    if (kv_ != nullptr && kv_->isInitialized()) {
        certPresent_ = kv_->hasKey(kKvNamespace, kKeyCertPem);
        keyPresent_  = kv_->hasKey(kKvNamespace, kKeyPrivPem);
        if (certPresent_) {
            uint8_t certBuf[2048];
            size_t outLen = 0U;
            if (kv_->getBytes(kKvNamespace, kKeyCertPem, certBuf, sizeof(certBuf), outLen) ==
                    storage::StorageResult::SUCCESS &&
                outLen > 0U) {
                computeCertFingerprint(certBuf, outLen, certFingerprint_);
            }
            CryptoRng::secureZero(certBuf, sizeof(certBuf));
        }
    }
    mode_ = (certPresent_ && keyPresent_)
                ? TransportSecurityMode::TRANS_TLS_ACTIVE
                : TransportSecurityMode::TRANS_TLS_REQUIRED_UNPROVISIONED;
}

void TransportSecurityManager::reportTlsInitResult(bool startedOk) {
    if (allowMockHttp_) {
        return;
    }
    if (certPresent_ && keyPresent_) {
        mode_ = startedOk ? TransportSecurityMode::TRANS_TLS_ACTIVE
                          : TransportSecurityMode::TRANS_TLS_INIT_FAILED;
    } else {
        mode_ = TransportSecurityMode::TRANS_TLS_REQUIRED_UNPROVISIONED;
    }
}

bool TransportSecurityManager::provisionTlsCredentials(const char* certPem, size_t certLen,
                                                       const char* privKeyPem, size_t keyLen) {
    if (kv_ == nullptr || !kv_->isInitialized() || certPem == nullptr || privKeyPem == nullptr) {
        return false;
    }
    if (certLen < 64U || certLen > 2040U || keyLen < 64U || keyLen > 2040U) {
        return false;
    }
    if (strstr(certPem, "-----BEGIN CERTIFICATE-----") == nullptr ||
        strstr(certPem, "-----END CERTIFICATE-----") == nullptr) {
        return false;
    }
    if (strstr(privKeyPem, "-----BEGIN ") == nullptr ||
        strstr(privKeyPem, "PRIVATE KEY-----") == nullptr) {
        return false;
    }
    if (kv_->putBytes(kKvNamespace, kKeyCertPem, reinterpret_cast<const uint8_t*>(certPem),
                      certLen) != storage::StorageResult::SUCCESS) {
        return false;
    }
    if (kv_->putBytes(kKvNamespace, kKeyPrivPem, reinterpret_cast<const uint8_t*>(privKeyPem),
                      keyLen) != storage::StorageResult::SUCCESS) {
        kv_->removeKey(kKvNamespace, kKeyCertPem);
        return false;
    }
    evaluateProvisioningStatus();
    return certPresent_ && keyPresent_;
}

bool TransportSecurityManager::clearTlsCredentials() {
    if (kv_ == nullptr || !kv_->isInitialized()) {
        return false;
    }
    kv_->removeKey(kKvNamespace, kKeyCertPem);
    kv_->removeKey(kKvNamespace, kKeyPrivPem);
    evaluateProvisioningStatus();
    return true;
}

bool TransportSecurityManager::areAuthenticatedEndpointsPermitted() const {
    return mode_ == TransportSecurityMode::TRANS_TLS_ACTIVE ||
           mode_ == TransportSecurityMode::TRANS_MOCK_ISOLATED_TEST;
}

bool TransportSecurityManager::shouldSetSecureCookieFlag() const {
    return mode_ == TransportSecurityMode::TRANS_TLS_ACTIVE;
}

TransportSecurityStatus TransportSecurityManager::getStatus() const {
    TransportSecurityStatus s{};
    s.mode = mode_;
#ifdef CONFIG_ESP_HTTPS_SERVER_ENABLE
    s.espHttpsServerSupported = true;
#else
    s.espHttpsServerSupported = false;
#endif
    s.perDeviceCertProvisioned        = (certPresent_ && keyPresent_);
    s.authenticatedEndpointsPermitted = areAuthenticatedEndpointsPermitted();
    s.secureCookiesRequired           = shouldSetSecureCookieFlag();
    s.maxConcurrentTlsSockets         = app_config::TLS_MAX_CONCURRENT_SOCKETS;
    s.estimatedHeapPerTlsSocketBytes  = 40960UL;  // ~40 KiB mbedTLS server session on ESP32
    // Honest hardware security reporting: Arduino-ESP32 prebuilt bootloader has these disabled.
    s.secureBootEnabled               = false;
    s.flashEncryptionEnabled          = false;
    s.nvsEncryptionEnabled            = false;
    strncpy(s.certFingerprintSha256, certFingerprint_, sizeof(s.certFingerprintSha256) - 1U);
    return s;
}

}  // namespace auth
}  // namespace tankview
