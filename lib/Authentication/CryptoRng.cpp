#include "CryptoRng.h"

#include <stdio.h>
#include <string.h>

#ifdef ARDUINO
#include <esp_system.h>
#include <mbedtls/platform_util.h>
#endif

namespace tankview {
namespace auth {

namespace {
bool gSimEntropyUnavailable = false;
}

void CryptoRng::setSimulateEntropyUnavailable(bool unavailable) {
    gSimEntropyUnavailable = unavailable;
}

bool CryptoRng::isEntropyAvailable() { return !gSimEntropyUnavailable; }

bool CryptoRng::fillRandom(uint8_t* outBuf, size_t len) {
    if (outBuf == nullptr || len == 0U || gSimEntropyUnavailable) {
        return false;
    }
#ifdef ARDUINO
    esp_fill_random(outBuf, len);
    return true;
#else
    FILE* f = fopen("/dev/urandom", "rb");
    if (f == nullptr) {
        return false;
    }
    const size_t n = fread(outBuf, 1U, len, f);
    fclose(f);
    return n == len;
#endif
}

bool CryptoRng::generateHexToken(char* outHex, size_t maxLen, size_t numBytes) {
    if (outHex == nullptr || numBytes == 0U || numBytes > 64U || maxLen < (numBytes * 2U + 1U)) {
        return false;
    }
    uint8_t raw[64];
    if (!fillRandom(raw, numBytes)) {
        secureZero(raw, sizeof(raw));
        return false;
    }
    static const char kHex[] = "0123456789abcdef";
    for (size_t i = 0U; i < numBytes; ++i) {
        outHex[i * 2U]      = kHex[(raw[i] >> 4) & 0x0FU];
        outHex[i * 2U + 1U] = kHex[raw[i] & 0x0FU];
    }
    outHex[numBytes * 2U] = '\0';
    secureZero(raw, sizeof(raw));
    return true;
}

bool CryptoRng::generateChallengeCode(char* outCode, size_t maxLen) {
    // 6 unambiguous uppercase alphanumeric chars (no 0/O/1/I/L)
    static const char kAlphabet[] = "23456789ABCDEFGHJKMNPQRSTUVWXYZ";
    constexpr size_t kAlphaLen    = sizeof(kAlphabet) - 1U;
    if (outCode == nullptr || maxLen < 7U) {
        return false;
    }
    uint8_t raw[6];
    if (!fillRandom(raw, sizeof(raw))) {
        secureZero(raw, sizeof(raw));
        return false;
    }
    for (size_t i = 0U; i < 6U; ++i) {
        outCode[i] = kAlphabet[raw[i] % kAlphaLen];
    }
    outCode[6] = '\0';
    secureZero(raw, sizeof(raw));
    return true;
}

void CryptoRng::secureZero(void* ptr, size_t len) {
    if (ptr == nullptr || len == 0U) {
        return;
    }
#ifdef ARDUINO
    mbedtls_platform_zeroize(ptr, len);
#else
    volatile uint8_t* p = static_cast<volatile uint8_t*>(ptr);
    for (size_t i = 0U; i < len; ++i) {
        p[i] = 0U;
    }
#endif
}

bool CryptoRng::constantTimeEqual(const uint8_t* a, const uint8_t* b, size_t len) {
    if (a == nullptr || b == nullptr) {
        return false;
    }
    volatile uint8_t diff = 0U;
    for (size_t i = 0U; i < len; ++i) {
        diff = static_cast<uint8_t>(diff | static_cast<uint8_t>(a[i] ^ b[i]));
    }
    return diff == 0U;
}

bool CryptoRng::constantTimeEqualStr(const char* a, const char* b) {
    if (a == nullptr || b == nullptr) {
        return false;
    }
    const size_t la = strlen(a);
    const size_t lb = strlen(b);
    volatile uint8_t diff = (la == lb) ? 0U : 1U;
    const size_t maxL     = (la < lb) ? la : lb;
    for (size_t i = 0U; i < maxL; ++i) {
        diff = static_cast<uint8_t>(diff | static_cast<uint8_t>(a[i] ^ b[i]));
    }
    return diff == 0U;
}

}  // namespace auth
}  // namespace tankview
