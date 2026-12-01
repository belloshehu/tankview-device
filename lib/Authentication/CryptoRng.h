#ifndef TANKVIEW_CRYPTO_RNG_H
#define TANKVIEW_CRYPTO_RNG_H

#include <stddef.h>
#include <stdint.h>

namespace tankview {
namespace auth {

// Cryptographic random number generator & constant-time / zeroize primitives (Phase 10 Sec 7 & 9).
// - Uses ESP32 hardware TRNG (`esp_fill_random()`) on target and OS CSPRNG (`/dev/urandom`) on host.
// - NEVER uses Arduino random(), timestamps, MAC addresses, or predictable counters!
// - Refuses to generate secrets if entropy is marked unavailable.
class CryptoRng {
public:
    static bool fillRandom(uint8_t* outBuf, size_t len);
    static bool generateHexToken(char* outHex, size_t maxLen, size_t numBytes);
    static bool generateChallengeCode(char* outCode, size_t maxLen);  // 6-char unambiguous alnum

    static void secureZero(void* ptr, size_t len);
    static bool constantTimeEqual(const uint8_t* a, const uint8_t* b, size_t len);
    static bool constantTimeEqualStr(const char* a, const char* b);

    // Host test fault-injection hook for testing missing entropy handling
    static void setSimulateEntropyUnavailable(bool unavailable);
    static bool isEntropyAvailable();
};

}  // namespace auth
}  // namespace tankview

#endif  // TANKVIEW_CRYPTO_RNG_H
