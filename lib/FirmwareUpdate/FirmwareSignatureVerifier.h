#ifndef TANKVIEW_FIRMWARE_SIGNATURE_VERIFIER_H
#define TANKVIEW_FIRMWARE_SIGNATURE_VERIFIER_H

#include <stddef.h>
#include <stdint.h>

#ifdef ARDUINO
#include <mbedtls/sha256.h>
#endif

#include "FirmwareUpdateTypes.h"

namespace tankview {
namespace ota {

// Pluggable cryptographic verification hook (for deterministic native host unit tests without
// pulling ESP-IDF mbedTLS into host builds; on ESP32 defaults to built-in mbedTLS ECDSA P-256).
class IFirmwareCryptoVerifier {
public:
    virtual ~IFirmwareCryptoVerifier() = default;
    virtual bool verifyEcdsaP256Sha256(const uint8_t* payload, size_t payloadLen,
                                       const char* signatureBase64,
                                       const char* publicKeyPem) const = 0;
};

// Application-level streaming SHA-256 + ECDSA P-256 (secp256r1) firmware & manifest verifier
// (Phase 17 Section 10). Explicitly distinct from hardware-enforced Secure Boot V2.
// Never contains private signing keys; production builds reject dev public keys.
class FirmwareSignatureVerifier {
public:
    explicit FirmwareSignatureVerifier(const IFirmwareCryptoVerifier* customVerifier = nullptr);

    // Selects built-in dev/staging public key (non-prod) or external injected prod public key.
    bool isSigningKeyConfigured() const;
    const char* getActiveKeyId() const;
    const char* getActivePublicKeyPem() const;

    // Optional override for host tests (never exposes private keys).
    void setPublicKeyOverrideForTest(const char* pubKeyPem, const char* keyId);

    // Streaming SHA-256 over the firmware binary chunks written to inactive OTA partition.
    void beginImageHash();
    void updateImageHash(const uint8_t* data, size_t len);
    bool finishImageHashHex(char outHex[65]);

    // Builds exact canonical payload matching scripts/package_firmware_release.mjs.
    static size_t buildCanonicalSigningString(const FirmwareReleaseManifest& m, char* out,
                                              size_t outCap);

    // Verifies both: (1) streamed binary SHA-256 == manifest.imageSha256 (constant-time)
    // and (2) ECDSA P-256 signature over canonical manifest payload against pinned public key.
    FirmwareUpdateError verifyManifestAndDigest(const FirmwareReleaseManifest& m,
                                                const char* computedImageSha256Hex) const;

    static bool verifyManifestSignatureOnly(const FirmwareReleaseManifest& m,
                                            const char* publicKeyPem,
                                            const IFirmwareCryptoVerifier* customVerifier = nullptr);

private:
    static bool decodeBase64(const char* b64, uint8_t* out, size_t outCap, size_t& outLen);
    static bool mbedtlsVerifyEcdsaP256(const uint8_t* payload, size_t payloadLen,
                                       const char* signatureBase64, const char* publicKeyPem);

    const IFirmwareCryptoVerifier* customVerifier_;
    const char*                    testPubKeyPem_;
    const char*                    testKeyId_;
    bool                           hashActive_;
#ifdef ARDUINO
    mbedtls_sha256_context         shaCtx_;
#else
    uint32_t                       hostHashAcc_[8];
    uint32_t                       hostTotalBytes_;
#endif
};

}  // namespace ota
}  // namespace tankview

#endif  // TANKVIEW_FIRMWARE_SIGNATURE_VERIFIER_H
