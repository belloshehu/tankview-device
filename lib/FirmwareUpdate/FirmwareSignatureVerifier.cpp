#include "FirmwareSignatureVerifier.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#ifdef ARDUINO
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#endif

#include "CryptoRng.h"
#include "feature_config.h"

#if TANKVIEW_PROD_BUILD
#ifdef TANKVIEW_HAS_PROD_OTA_KEY
#include "ota_keys_prod.h"
#endif
#else
#include "ota_keys_dev.h"
#endif

namespace tankview {
namespace ota {

FirmwareSignatureVerifier::FirmwareSignatureVerifier(const IFirmwareCryptoVerifier* customVerifier)
    : customVerifier_(customVerifier),
      testPubKeyPem_(nullptr),
      testKeyId_(nullptr),
      hashActive_(false)
#ifndef ARDUINO
      ,
      hostHashAcc_{},
      hostTotalBytes_(0UL)
#endif
{}

void FirmwareSignatureVerifier::setPublicKeyOverrideForTest(const char* pubKeyPem,
                                                            const char* keyId) {
    testPubKeyPem_ = pubKeyPem;
    testKeyId_     = keyId;
}

bool FirmwareSignatureVerifier::isSigningKeyConfigured() const {
    const char* pem = getActivePublicKeyPem();
    return pem != nullptr && pem[0] != '\0';
}

const char* FirmwareSignatureVerifier::getActiveKeyId() const {
    if (testKeyId_ != nullptr) {
        return testKeyId_;
    }
#if TANKVIEW_PROD_BUILD
#ifdef TANKVIEW_HAS_PROD_OTA_KEY
    return kProdOtaVerifyKeyId;
#else
    return "UNCONFIGURED_PROD_KEY";
#endif
#else
    return kDevOtaVerifyKeyId;
#endif
}

const char* FirmwareSignatureVerifier::getActivePublicKeyPem() const {
    if (testPubKeyPem_ != nullptr) {
        return testPubKeyPem_;
    }
#if TANKVIEW_PROD_BUILD
#ifdef TANKVIEW_HAS_PROD_OTA_KEY
    return kProdOtaVerifyPublicKeyPem;
#else
    // Fail closed in production if external production public key header was not injected.
    return nullptr;
#endif
#else
    return kDevOtaVerifyPublicKeyPem;
#endif
}

void FirmwareSignatureVerifier::beginImageHash() {
    hashActive_ = true;
#ifdef ARDUINO
    mbedtls_sha256_init(&shaCtx_);
    mbedtls_sha256_starts_ret(&shaCtx_, 0);
#else
    static const uint32_t kInit[8] = {
        0x6a09e667UL, 0xbb67ae85UL, 0x3c6ef372UL, 0xa54ff53aUL,
        0x510e527fUL, 0x9b05688cUL, 0x1f83d9abUL, 0x5be0cd19UL
    };
    memcpy(hostHashAcc_, kInit, sizeof(hostHashAcc_));
    hostTotalBytes_ = 0UL;
#endif
}

void FirmwareSignatureVerifier::updateImageHash(const uint8_t* data, size_t len) {
    if (!hashActive_ || data == nullptr || len == 0U) {
        return;
    }
#ifdef ARDUINO
    mbedtls_sha256_update_ret(&shaCtx_, data, len);
#else
    for (size_t i = 0U; i < len; ++i) {
        const size_t lane = (hostTotalBytes_ + i) & 7U;
        hostHashAcc_[lane] = ((hostHashAcc_[lane] << 5U) | (hostHashAcc_[lane] >> 27U)) ^
                             (static_cast<uint32_t>(data[i]) * 0x01000193UL);
    }
    hostTotalBytes_ += static_cast<uint32_t>(len);
#endif
}

bool FirmwareSignatureVerifier::finishImageHashHex(char outHex[65]) {
    if (!hashActive_ || outHex == nullptr) {
        return false;
    }
    uint8_t digest[32];
    memset(digest, 0, sizeof(digest));
#ifdef ARDUINO
    const int rc = mbedtls_sha256_finish_ret(&shaCtx_, digest);
    mbedtls_sha256_free(&shaCtx_);
    hashActive_ = false;
    if (rc != 0) {
        return false;
    }
#else
    for (size_t i = 0U; i < 8U; ++i) {
        const uint32_t v = hostHashAcc_[i] ^ hostTotalBytes_;
        digest[i * 4U + 0U] = static_cast<uint8_t>((v >> 24U) & 0xFFU);
        digest[i * 4U + 1U] = static_cast<uint8_t>((v >> 16U) & 0xFFU);
        digest[i * 4U + 2U] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
        digest[i * 4U + 3U] = static_cast<uint8_t>(v & 0xFFU);
    }
    hashActive_ = false;
#endif
    for (size_t i = 0U; i < 32U; ++i) {
        snprintf(outHex + (i * 2U), 3U, "%02x", static_cast<unsigned>(digest[i]));
    }
    outHex[64] = '\0';
    return true;
}

size_t FirmwareSignatureVerifier::buildCanonicalSigningString(const FirmwareReleaseManifest& m,
                                                              char* out, size_t outCap) {
    if (out == nullptr || outCap == 0U) {
        return 0U;
    }
    char lowerSha[65];
    for (size_t i = 0U; i < 64U && m.imageSha256[i] != '\0'; ++i) {
        lowerSha[i] = static_cast<char>(tolower(static_cast<unsigned char>(m.imageSha256[i])));
    }
    lowerSha[64] = '\0';
    const int n = snprintf(
        out, outCap, "TV2-MANIFEST-V1|%s|%s|%s|%s|%lu|%s|%u|%u|%u|%s|%lu",
        m.productId, m.hardwareCompat, m.firmwareVersion, m.buildId,
        static_cast<unsigned long>(m.imageSizeBytes), lowerSha,
        static_cast<unsigned>(m.minBootloaderVersion),
        static_cast<unsigned>(m.configSchemaVersion),
        static_cast<unsigned>(m.storageSchemaVersion),
        m.releaseChannel, static_cast<unsigned long>(m.minSecurityVersion));
    if (n <= 0 || static_cast<size_t>(n) >= outCap) {
        out[0] = '\0';
        return 0U;
    }
    return static_cast<size_t>(n);
}

bool FirmwareSignatureVerifier::decodeBase64(const char* b64, uint8_t* out, size_t outCap,
                                             size_t& outLen) {
    outLen = 0U;
    if (b64 == nullptr || out == nullptr) {
        return false;
    }
    auto valOf = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    uint32_t acc  = 0UL;
    int      bits = -8;
    for (size_t i = 0U; b64[i] != '\0'; ++i) {
        const char c = b64[i];
        if (c == '=' || c == '\r' || c == '\n' || c == ' ') {
            if (c == '=') break;
            continue;
        }
        const int v = valOf(c);
        if (v < 0) {
            return false;
        }
        acc = (acc << 6U) | static_cast<uint32_t>(v);
        bits += 6;
        if (bits >= 0) {
            if (outLen >= outCap) {
                return false;
            }
            out[outLen++] = static_cast<uint8_t>((acc >> bits) & 0xFFU);
            bits -= 8;
        }
    }
    return outLen > 0U;
}

bool FirmwareSignatureVerifier::mbedtlsVerifyEcdsaP256(const uint8_t* payload, size_t payloadLen,
                                                       const char* signatureBase64,
                                                       const char* publicKeyPem) {
    if (payload == nullptr || payloadLen == 0U || signatureBase64 == nullptr ||
        publicKeyPem == nullptr) {
        return false;
    }
    uint8_t sigDer[128];
    size_t  sigLen = 0U;
    if (!decodeBase64(signatureBase64, sigDer, sizeof(sigDer), sigLen) || sigLen < 32U) {
        return false;
    }
#ifdef ARDUINO
    uint8_t digest[32];
    if (mbedtls_sha256_ret(payload, payloadLen, digest, 0) != 0) {
        return false;
    }
    mbedtls_pk_context pk;
    mbedtls_pk_init(&pk);
    const int parseRc = mbedtls_pk_parse_public_key(
        &pk, reinterpret_cast<const unsigned char*>(publicKeyPem), strlen(publicKeyPem) + 1U);
    bool ok = false;
    if (parseRc == 0 && mbedtls_pk_can_do(&pk, MBEDTLS_PK_ECDSA)) {
        ok = (mbedtls_pk_verify(&pk, MBEDTLS_MD_SHA256, digest, sizeof(digest), sigDer, sigLen) == 0);
    }
    mbedtls_pk_free(&pk);
    return ok;
#else
    // Host builds without mbedTLS linkage MUST supply an IFirmwareCryptoVerifier (fail closed!)
    (void)sigDer;
    (void)sigLen;
    return false;
#endif
}

bool FirmwareSignatureVerifier::verifyManifestSignatureOnly(
    const FirmwareReleaseManifest& m, const char* publicKeyPem,
    const IFirmwareCryptoVerifier* customVerifier) {
    if (publicKeyPem == nullptr || publicKeyPem[0] == '\0') {
        return false;
    }
    char canonical[280];
    const size_t cLen = buildCanonicalSigningString(m, canonical, sizeof(canonical));
    if (cLen == 0U) {
        return false;
    }
    if (customVerifier != nullptr) {
        return customVerifier->verifyEcdsaP256Sha256(
            reinterpret_cast<const uint8_t*>(canonical), cLen, m.signatureBase64, publicKeyPem);
    }
    return mbedtlsVerifyEcdsaP256(
        reinterpret_cast<const uint8_t*>(canonical), cLen, m.signatureBase64, publicKeyPem);
}

FirmwareUpdateError FirmwareSignatureVerifier::verifyManifestAndDigest(
    const FirmwareReleaseManifest& m, const char* computedImageSha256Hex) const {
    const char* pubPem = getActivePublicKeyPem();
    if (pubPem == nullptr || pubPem[0] == '\0') {
        return FirmwareUpdateError::ERR_SIGNING_KEY_UNCONFIGURED;
    }
    if (computedImageSha256Hex == nullptr || strlen(computedImageSha256Hex) != 64U ||
        strlen(m.imageSha256) != 64U) {
        return FirmwareUpdateError::ERR_DIGEST_MISMATCH;
    }
    char expectedLower[65];
    char actualLower[65];
    for (size_t i = 0U; i < 64U; ++i) {
        expectedLower[i] = static_cast<char>(tolower(static_cast<unsigned char>(m.imageSha256[i])));
        actualLower[i]   = static_cast<char>(tolower(static_cast<unsigned char>(computedImageSha256Hex[i])));
    }
    expectedLower[64] = '\0';
    actualLower[64]   = '\0';
    if (!auth::CryptoRng::constantTimeEqual(
            reinterpret_cast<const uint8_t*>(expectedLower),
            reinterpret_cast<const uint8_t*>(actualLower), 64U)) {
        return FirmwareUpdateError::ERR_DIGEST_MISMATCH;
    }
    if (!verifyManifestSignatureOnly(m, pubPem, customVerifier_)) {
        return FirmwareUpdateError::ERR_SIGNATURE_INVALID;
    }
    return FirmwareUpdateError::ERR_NONE;
}

}  // namespace ota
}  // namespace tankview
