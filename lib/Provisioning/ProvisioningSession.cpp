#include "ProvisioningSession.h"

#include <stdio.h>
#include <string.h>

#ifdef ARDUINO
#include <esp_system.h>
#endif

namespace tankview {
namespace provisioning {

ProvisioningSession::ProvisioningSession()
    : active_(false),
      startMs_(0UL),
      lastActivityMs_(0UL),
      maxDurationSec_(app_config::WIFI_PROVISIONING_TIMEOUT_SEC),
      idleTimeoutSec_(app_config::WIFI_PROVISIONING_IDLE_SEC),
      rateWindowStartMs_(0UL),
      attemptsInWindow_(0U),
      rejectedAuthCount_(0UL),
      rateLimitedCount_(0UL) {
    memset(token_, 0, sizeof(token_));
}

void ProvisioningSession::generateToken(char* outHex16) {
    uint8_t bytes[8];
#ifdef ARDUINO
    esp_fill_random(bytes, sizeof(bytes));
#else
    static uint32_t sTokenRng = 0x91E10DA5UL;
    for (size_t i = 0U; i < sizeof(bytes); ++i) {
        sTokenRng ^= (sTokenRng << 13);
        sTokenRng ^= (sTokenRng >> 17);
        sTokenRng ^= (sTokenRng << 5);
        bytes[i] = static_cast<uint8_t>(sTokenRng & 0xFFU);
    }
#endif
    static const char kHex[] = "0123456789abcdef";
    for (size_t i = 0U; i < 8U; ++i) {
        outHex16[i * 2U]      = kHex[(bytes[i] >> 4U) & 0x0FU];
        outHex16[i * 2U + 1U] = kHex[bytes[i] & 0x0FU];
    }
    outHex16[16U] = '\0';
}

void ProvisioningSession::begin(hal::TimeMs nowMs, uint32_t maxDurationSec,
                                uint32_t idleTimeoutSec) {
    active_            = true;
    startMs_           = nowMs;
    lastActivityMs_    = nowMs;
    maxDurationSec_    = (maxDurationSec >= 60UL) ? maxDurationSec : 60UL;
    idleTimeoutSec_    = (idleTimeoutSec >= 30UL) ? idleTimeoutSec : 30UL;
    rateWindowStartMs_ = nowMs;
    attemptsInWindow_  = 0U;
    generateToken(token_);
}

void ProvisioningSession::end() {
    active_ = false;
    memset(token_, 0, sizeof(token_));
}

void ProvisioningSession::recordActivity(hal::TimeMs nowMs) {
    if (active_) {
        lastActivityMs_ = nowMs;
    }
}

bool ProvisioningSession::isExpired(hal::TimeMs nowMs) const {
    if (!active_) {
        return true;
    }
    const uint32_t totalElapsedSec = (nowMs - startMs_) / 1000UL;
    const uint32_t idleElapsedSec  = (nowMs - lastActivityMs_) / 1000UL;
    return (totalElapsedSec >= maxDurationSec_) || (idleElapsedSec >= idleTimeoutSec_);
}

uint32_t ProvisioningSession::getRemainingSec(hal::TimeMs nowMs) const {
    if (!active_ || isExpired(nowMs)) {
        return 0UL;
    }
    const uint32_t remAbs  = maxDurationSec_ - ((nowMs - startMs_) / 1000UL);
    const uint32_t remIdle = idleTimeoutSec_ - ((nowMs - lastActivityMs_) / 1000UL);
    return (remAbs < remIdle) ? remAbs : remIdle;
}

bool ProvisioningSession::validateAuthorizedRequest(const char* presentedToken, hal::TimeMs nowMs,
                                                    bool& outRateLimited) {
    outRateLimited = false;
    if (!active_ || isExpired(nowMs)) {
        ++rejectedAuthCount_;
        return false;
    }

    // Sliding 60 s rate-limit window
    if ((nowMs - rateWindowStartMs_) >= 60000UL) {
        rateWindowStartMs_ = nowMs;
        attemptsInWindow_  = 0U;
    }
    if (attemptsInWindow_ >= app_config::WIFI_PROV_MAX_ATTEMPTS_PER_MIN) {
        outRateLimited = true;
        ++rateLimitedCount_;
        return false;
    }
    ++attemptsInWindow_;

    if (presentedToken == nullptr || strlen(presentedToken) != 16U) {
        ++rejectedAuthCount_;
        return false;
    }

    // Constant-time comparison
    uint8_t diff = 0U;
    for (size_t i = 0U; i < 16U; ++i) {
        diff |= static_cast<uint8_t>(token_[i] ^ presentedToken[i]);
    }
    if (diff != 0U) {
        ++rejectedAuthCount_;
        return false;
    }

    lastActivityMs_ = nowMs;
    return true;
}

}  // namespace provisioning
}  // namespace tankview
