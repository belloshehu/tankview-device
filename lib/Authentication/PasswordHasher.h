#ifndef TANKVIEW_PASSWORD_HASHER_H
#define TANKVIEW_PASSWORD_HASHER_H

#include <stddef.h>
#include <stdint.h>

#include "app_config.h"

namespace tankview {
namespace auth {

enum class PasswordHashAlgorithm : uint8_t {
    ALG_NONE = 0,
    ALG_PBKDF2_HMAC_SHA256 = 1
};

struct PasswordHashRecord {
    PasswordHashAlgorithm algorithm;
    uint16_t              paramSchemaVersion;
    uint32_t              iterations;
    uint8_t               salt[app_config::AUTH_SALT_BYTES];
    uint8_t               hash[app_config::AUTH_HASH_BYTES];
};

// PBKDF2-HMAC-SHA256 password hashing & SHA-256 helper (Phase 10 Section 7).
// - On ESP32: uses hardware-accelerated mbedTLS (`mbedtls_pkcs5_pbkdf2_hmac` + `MBEDTLS_MD_SHA256`).
// - On host native: uses RFC 2898 / FIPS 180-4 matched PBKDF2-HMAC-SHA256 for deterministic tests.
// - Constant-time verification + `CryptoRng::secureZero()` on all intermediate buffers.
class PasswordHasher {
public:
    explicit PasswordHasher(uint32_t defaultIterations = app_config::AUTH_PBKDF2_PROD_ITERATIONS,
                            bool allowTestLowIterations = false);

    void setDefaultIterations(uint32_t iterations, bool allowTestLowIterations = false);
    uint32_t getDefaultIterations() const { return defaultIterations_; }

    // Generate unique 128-bit CSPRNG salt + derive 256-bit PBKDF2-HMAC-SHA256 hash
    bool hashPassword(const char* password, size_t passwordLen,
                      PasswordHashRecord& outRecord) const;

    // Derive PBKDF2-HMAC-SHA256 with caller-supplied salt & iterations (for known-answer tests)
    static bool derivePbkdf2Sha256(const uint8_t* password, size_t passwordLen, const uint8_t* salt,
                                   size_t saltLen, uint32_t iterations, uint8_t* outKey,
                                   size_t keyLen);

    // Constant-time password verification against stored PasswordHashRecord
    bool verifyPassword(const char* password, size_t passwordLen,
                        const PasswordHashRecord& stored) const;

    bool needsRehash(const PasswordHashRecord& stored) const;

    // General SHA-256 digest (used by SessionManager to store token hashes instead of raw tokens)
    static bool sha256(const uint8_t* data, size_t len, uint8_t outDigest[32]);

private:
    uint32_t defaultIterations_;
    bool     allowTestLow_;
};

}  // namespace auth
}  // namespace tankview

#endif  // TANKVIEW_PASSWORD_HASHER_H
