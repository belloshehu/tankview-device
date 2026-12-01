#include "PasswordHasher.h"

#include <string.h>

#ifdef ARDUINO
#include <mbedtls/md.h>
#include <mbedtls/pkcs5.h>
#include <mbedtls/sha256.h>
#endif

#include "CryptoRng.h"

namespace tankview {
namespace auth {

#ifndef ARDUINO
namespace {

// Standard FIPS 180-4 SHA-256 & RFC 2104 HMAC-SHA256 strictly for host [env:native] verification
// (on ESP32 hardware, native mbedTLS hardware SHA-256 + mbedtls_pkcs5_pbkdf2_hmac are used!).
inline uint32_t rotr32(uint32_t x, uint32_t n) { return (x >> n) | (x << (32U - n)); }

struct HostSha256Ctx {
    uint32_t state[8];
    uint64_t bitCount;
    uint8_t  buf[64];
    size_t   bufLen;
};

void hostSha256Transform(HostSha256Ctx& ctx, const uint8_t block[64]) {
    static const uint32_t kK[64] = {
        0x428a2f98UL, 0x71374491UL, 0xb5c0fbcfUL, 0xe9b5dba5UL, 0x3956c25bUL, 0x59f111f1UL,
        0x923f82a4UL, 0xab1c5ed5UL, 0xd807aa98UL, 0x12835b01UL, 0x243185beUL, 0x550c7dc3UL,
        0x72be5d74UL, 0x80deb1feUL, 0x9bdc06a7UL, 0xc19bf174UL, 0xe49b69c1UL, 0xefbe4786UL,
        0x0fc19dc6UL, 0x240ca1ccUL, 0x2de92c6fUL, 0x4a7484aaUL, 0x5cb0a9dcUL, 0x76f988daUL,
        0x983e5152UL, 0xa831c66dUL, 0xb00327c8UL, 0xbf597fc7UL, 0xc6e00bf3UL, 0xd5a79147UL,
        0x06ca6351UL, 0x14292967UL, 0x27b70a85UL, 0x2e1b2138UL, 0x4d2c6dfcUL, 0x53380d13UL,
        0x650a7354UL, 0x766a0abbUL, 0x81c2c92eUL, 0x92722c85UL, 0xa2bfe8a1UL, 0xa81a664bUL,
        0xc24b8b70UL, 0xc76c51a3UL, 0xd192e819UL, 0xd6990624UL, 0xf40e3585UL, 0x106aa070UL,
        0x19a4c116UL, 0x1e376c08UL, 0x2748774cUL, 0x34b0bcb5UL, 0x391c0cb3UL, 0x4ed8aa4aUL,
        0x5b9cca4fUL, 0x682e6ff3UL, 0x748f82eeUL, 0x78a5636fUL, 0x84c87814UL, 0x8cc70208UL,
        0x90befffaUL, 0xa4506cebUL, 0xbef9a3f7UL, 0xc67178f2UL};

    uint32_t w[64];
    for (size_t i = 0U; i < 16U; ++i) {
        w[i] = (static_cast<uint32_t>(block[i * 4U]) << 24) |
               (static_cast<uint32_t>(block[i * 4U + 1U]) << 16) |
               (static_cast<uint32_t>(block[i * 4U + 2U]) << 8) |
               static_cast<uint32_t>(block[i * 4U + 3U]);
    }
    for (size_t i = 16U; i < 64U; ++i) {
        const uint32_t s0 = rotr32(w[i - 15U], 7U) ^ rotr32(w[i - 15U], 18U) ^ (w[i - 15U] >> 3U);
        const uint32_t s1 = rotr32(w[i - 2U], 17U) ^ rotr32(w[i - 2U], 19U) ^ (w[i - 2U] >> 10U);
        w[i]              = w[i - 16U] + s0 + w[i - 7U] + s1;
    }

    uint32_t a = ctx.state[0], b = ctx.state[1], c = ctx.state[2], d = ctx.state[3];
    uint32_t e = ctx.state[4], f = ctx.state[5], g = ctx.state[6], h = ctx.state[7];
    for (size_t i = 0U; i < 64U; ++i) {
        const uint32_t S1    = rotr32(e, 6U) ^ rotr32(e, 11U) ^ rotr32(e, 25U);
        const uint32_t ch    = (e & f) ^ ((~e) & g);
        const uint32_t temp1 = h + S1 + ch + kK[i] + w[i];
        const uint32_t S0    = rotr32(a, 2U) ^ rotr32(a, 13U) ^ rotr32(a, 22U);
        const uint32_t maj   = (a & b) ^ (a & c) ^ (b & c);
        const uint32_t temp2 = S0 + maj;
        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }
    ctx.state[0] += a;
    ctx.state[1] += b;
    ctx.state[2] += c;
    ctx.state[3] += d;
    ctx.state[4] += e;
    ctx.state[5] += f;
    ctx.state[6] += g;
    ctx.state[7] += h;
    CryptoRng::secureZero(w, sizeof(w));
}

void hostSha256Init(HostSha256Ctx& ctx) {
    ctx.state[0] = 0x6a09e667UL;
    ctx.state[1] = 0xbb67ae85UL;
    ctx.state[2] = 0x3c6ef372UL;
    ctx.state[3] = 0xa54ff53aUL;
    ctx.state[4] = 0x510e527fUL;
    ctx.state[5] = 0x9b05688cUL;
    ctx.state[6] = 0x1f83d9abUL;
    ctx.state[7] = 0x5be0cd19UL;
    ctx.bitCount = 0ULL;
    ctx.bufLen   = 0U;
}

void hostSha256Update(HostSha256Ctx& ctx, const uint8_t* data, size_t len) {
    for (size_t i = 0U; i < len; ++i) {
        ctx.buf[ctx.bufLen++] = data[i];
        if (ctx.bufLen == 64U) {
            hostSha256Transform(ctx, ctx.buf);
            ctx.bitCount += 512ULL;
            ctx.bufLen = 0U;
        }
    }
}

void hostSha256Final(HostSha256Ctx& ctx, uint8_t out[32]) {
    ctx.bitCount += static_cast<uint64_t>(ctx.bufLen) * 8ULL;
    ctx.buf[ctx.bufLen++] = 0x80U;
    if (ctx.bufLen > 56U) {
        while (ctx.bufLen < 64U) {
            ctx.buf[ctx.bufLen++] = 0U;
        }
        hostSha256Transform(ctx, ctx.buf);
        ctx.bufLen = 0U;
    }
    while (ctx.bufLen < 56U) {
        ctx.buf[ctx.bufLen++] = 0U;
    }
    for (int i = 7; i >= 0; --i) {
        ctx.buf[ctx.bufLen++] = static_cast<uint8_t>((ctx.bitCount >> (i * 8)) & 0xFFULL);
    }
    hostSha256Transform(ctx, ctx.buf);
    for (size_t i = 0U; i < 8U; ++i) {
        out[i * 4U]      = static_cast<uint8_t>((ctx.state[i] >> 24) & 0xFFU);
        out[i * 4U + 1U] = static_cast<uint8_t>((ctx.state[i] >> 16) & 0xFFU);
        out[i * 4U + 2U] = static_cast<uint8_t>((ctx.state[i] >> 8) & 0xFFU);
        out[i * 4U + 3U] = static_cast<uint8_t>(ctx.state[i] & 0xFFU);
    }
    CryptoRng::secureZero(&ctx, sizeof(ctx));
}

void hostHmacSha256(const uint8_t* key, size_t keyLen, const uint8_t* msg, size_t msgLen,
                    uint8_t out[32]) {
    uint8_t kBlock[64];
    memset(kBlock, 0, sizeof(kBlock));
    if (keyLen > 64U) {
        HostSha256Ctx hc{};
        hostSha256Init(hc);
        hostSha256Update(hc, key, keyLen);
        hostSha256Final(hc, kBlock);
    } else if (keyLen > 0U) {
        memcpy(kBlock, key, keyLen);
    }

    uint8_t ipad[64], opad[64];
    for (size_t i = 0U; i < 64U; ++i) {
        ipad[i] = static_cast<uint8_t>(kBlock[i] ^ 0x36U);
        opad[i] = static_cast<uint8_t>(kBlock[i] ^ 0x5CU);
    }

    uint8_t inner[32];
    HostSha256Ctx ic{};
    hostSha256Init(ic);
    hostSha256Update(ic, ipad, 64U);
    hostSha256Update(ic, msg, msgLen);
    hostSha256Final(ic, inner);

    HostSha256Ctx oc{};
    hostSha256Init(oc);
    hostSha256Update(oc, opad, 64U);
    hostSha256Update(oc, inner, 32U);
    hostSha256Final(oc, out);

    CryptoRng::secureZero(kBlock, sizeof(kBlock));
    CryptoRng::secureZero(ipad, sizeof(ipad));
    CryptoRng::secureZero(opad, sizeof(opad));
    CryptoRng::secureZero(inner, sizeof(inner));
}

}  // namespace
#endif

PasswordHasher::PasswordHasher(uint32_t defaultIterations, bool allowTestLowIterations)
    : defaultIterations_(defaultIterations), allowTestLow_(allowTestLowIterations) {
    if (!allowTestLow_ && defaultIterations_ < app_config::AUTH_PBKDF2_MIN_PROD_ITERATIONS) {
        defaultIterations_ = app_config::AUTH_PBKDF2_PROD_ITERATIONS;
    }
}

void PasswordHasher::setDefaultIterations(uint32_t iterations, bool allowTestLowIterations) {
    allowTestLow_ = allowTestLowIterations;
    if (!allowTestLow_ && iterations < app_config::AUTH_PBKDF2_MIN_PROD_ITERATIONS) {
        defaultIterations_ = app_config::AUTH_PBKDF2_PROD_ITERATIONS;
    } else {
        defaultIterations_ = (iterations == 0UL) ? 1UL : iterations;
    }
}

bool PasswordHasher::sha256(const uint8_t* data, size_t len, uint8_t outDigest[32]) {
    if (outDigest == nullptr || (data == nullptr && len > 0U)) {
        return false;
    }
#ifdef ARDUINO
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    const int r1 = mbedtls_sha256_starts_ret(&ctx, 0);
    const int r2 = (r1 == 0) ? mbedtls_sha256_update_ret(&ctx, data, len) : r1;
    const int r3 = (r2 == 0) ? mbedtls_sha256_finish_ret(&ctx, outDigest) : r2;
    mbedtls_sha256_free(&ctx);
    return r3 == 0;
#else
    HostSha256Ctx ctx{};
    hostSha256Init(ctx);
    if (len > 0U) {
        hostSha256Update(ctx, data, len);
    }
    hostSha256Final(ctx, outDigest);
    return true;
#endif
}

bool PasswordHasher::derivePbkdf2Sha256(const uint8_t* password, size_t passwordLen,
                                        const uint8_t* salt, size_t saltLen, uint32_t iterations,
                                        uint8_t* outKey, size_t keyLen) {
    if (password == nullptr || salt == nullptr || outKey == nullptr || iterations == 0UL ||
        keyLen == 0U) {
        return false;
    }
#ifdef ARDUINO
    mbedtls_md_context_t mdCtx;
    mbedtls_md_init(&mdCtx);
    const mbedtls_md_info_t* info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (info == nullptr || mbedtls_md_setup(&mdCtx, info, 1) != 0) {
        mbedtls_md_free(&mdCtx);
        return false;
    }
    const int rc = mbedtls_pkcs5_pbkdf2_hmac(&mdCtx, password, passwordLen, salt, saltLen,
                                             iterations, static_cast<uint32_t>(keyLen), outKey);
    mbedtls_md_free(&mdCtx);
    return rc == 0;
#else
    if (saltLen > 60U) {
        return false;
    }
    const size_t blocks = (keyLen + 31U) / 32U;
    uint8_t saltBlk[64];
    uint8_t u[32];
    uint8_t t[32];
    size_t written = 0U;

    for (size_t blk = 1U; blk <= blocks; ++blk) {
        memcpy(saltBlk, salt, saltLen);
        saltBlk[saltLen]      = static_cast<uint8_t>((blk >> 24) & 0xFFU);
        saltBlk[saltLen + 1U] = static_cast<uint8_t>((blk >> 16) & 0xFFU);
        saltBlk[saltLen + 2U] = static_cast<uint8_t>((blk >> 8) & 0xFFU);
        saltBlk[saltLen + 3U] = static_cast<uint8_t>(blk & 0xFFU);

        hostHmacSha256(password, passwordLen, saltBlk, saltLen + 4U, u);
        memcpy(t, u, 32U);
        for (uint32_t iter = 1UL; iter < iterations; ++iter) {
            hostHmacSha256(password, passwordLen, u, 32U, u);
            for (size_t k = 0U; k < 32U; ++k) {
                t[k] ^= u[k];
            }
        }
        const size_t toCopy = ((keyLen - written) < 32U) ? (keyLen - written) : 32U;
        memcpy(outKey + written, t, toCopy);
        written += toCopy;
    }
    CryptoRng::secureZero(saltBlk, sizeof(saltBlk));
    CryptoRng::secureZero(u, sizeof(u));
    CryptoRng::secureZero(t, sizeof(t));
    return true;
#endif
}

bool PasswordHasher::hashPassword(const char* password, size_t passwordLen,
                                  PasswordHashRecord& outRecord) const {
    if (password == nullptr || passwordLen == 0U) {
        return false;
    }
    memset(&outRecord, 0, sizeof(outRecord));
    if (!CryptoRng::fillRandom(outRecord.salt, sizeof(outRecord.salt))) {
        return false;
    }
    outRecord.algorithm          = PasswordHashAlgorithm::ALG_PBKDF2_HMAC_SHA256;
    outRecord.paramSchemaVersion = 1U;
    outRecord.iterations         = defaultIterations_;
    const bool ok = derivePbkdf2Sha256(reinterpret_cast<const uint8_t*>(password), passwordLen,
                                       outRecord.salt, sizeof(outRecord.salt), outRecord.iterations,
                                       outRecord.hash, sizeof(outRecord.hash));
    if (!ok) {
        CryptoRng::secureZero(&outRecord, sizeof(outRecord));
    }
    return ok;
}

bool PasswordHasher::verifyPassword(const char* password, size_t passwordLen,
                                    const PasswordHashRecord& stored) const {
    if (password == nullptr || passwordLen == 0U ||
        stored.algorithm != PasswordHashAlgorithm::ALG_PBKDF2_HMAC_SHA256 ||
        stored.iterations == 0UL) {
        return false;
    }
    uint8_t derived[app_config::AUTH_HASH_BYTES];
    const bool ok = derivePbkdf2Sha256(reinterpret_cast<const uint8_t*>(password), passwordLen,
                                       stored.salt, sizeof(stored.salt), stored.iterations, derived,
                                       sizeof(derived));
    const bool match = ok && CryptoRng::constantTimeEqual(derived, stored.hash, sizeof(derived));
    CryptoRng::secureZero(derived, sizeof(derived));
    return match;
}

bool PasswordHasher::needsRehash(const PasswordHashRecord& stored) const {
    return stored.algorithm != PasswordHashAlgorithm::ALG_PBKDF2_HMAC_SHA256 ||
           stored.iterations < defaultIterations_;
}

}  // namespace auth
}  // namespace tankview
