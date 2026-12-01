#include "LoginRateLimiter.h"

#include <string.h>

namespace tankview {
namespace auth {

LoginRateLimiter::LoginRateLimiter(const hal::IClock& clock)
    : clock_(clock),
      globalWindowStartMs_(0UL),
      globalFailCount_(0U),
      globalBlockedUntilMs_(0UL),
      totalFailures_(0UL),
      totalBlocked_(0UL) {
    reset();
}

void LoginRateLimiter::reset() {
    memset(accountBuckets_, 0, sizeof(accountBuckets_));
    memset(clientBuckets_, 0, sizeof(clientBuckets_));
    globalWindowStartMs_  = 0UL;
    globalFailCount_      = 0U;
    globalBlockedUntilMs_ = 0UL;
    totalFailures_        = 0UL;
    totalBlocked_         = 0UL;
}

uint32_t LoginRateLimiter::computeCooldownSec(uint8_t fails) const {
    if (fails < app_config::AUTH_LOGIN_MAX_FAILS_WINDOW) {
        return 0UL;
    }
    const uint8_t over = static_cast<uint8_t>(fails - app_config::AUTH_LOGIN_MAX_FAILS_WINDOW);
    uint32_t sec       = app_config::AUTH_LOGIN_BASE_COOLDOWN_SEC;
    const uint8_t sh   = (over > 5U) ? 5U : over;
    for (uint8_t i = 0U; i < sh; ++i) {
        sec *= 2UL;
        if (sec >= app_config::AUTH_LOGIN_MAX_COOLDOWN_SEC) {
            return app_config::AUTH_LOGIN_MAX_COOLDOWN_SEC;
        }
    }
    return sec;
}

const LoginRateLimiter::Bucket* LoginRateLimiter::findConst(const Bucket* arr, size_t cap,
                                                            const char* key) const {
    if (key == nullptr || key[0] == '\0') {
        return nullptr;
    }
    for (size_t i = 0U; i < cap; ++i) {
        if (arr[i].inUse && strcmp(arr[i].key, key) == 0) {
            return &arr[i];
        }
    }
    return nullptr;
}

LoginRateLimiter::Bucket* LoginRateLimiter::findOrAlloc(Bucket* arr, size_t cap, const char* key,
                                                        hal::TimeMs nowMs) {
    const char* safe = (key != nullptr && key[0] != '\0') ? key : "unknown";
    size_t freeIdx   = cap;
    size_t oldestIdx = 0U;
    hal::TimeMs maxA = 0UL;

    for (size_t i = 0U; i < cap; ++i) {
        if (arr[i].inUse) {
            if (strcmp(arr[i].key, safe) == 0) {
                arr[i].lastSeenMs = nowMs;
                return &arr[i];
            }
            const hal::TimeMs age = nowMs - arr[i].lastSeenMs;
            if (age >= maxA) {
                maxA      = age;
                oldestIdx = i;
            }
        } else if (freeIdx == cap) {
            freeIdx = i;
        }
    }
    const size_t idx = (freeIdx < cap) ? freeIdx : oldestIdx;
    memset(&arr[idx], 0, sizeof(arr[idx]));
    arr[idx].inUse         = true;
    arr[idx].lastSeenMs    = nowMs;
    arr[idx].windowStartMs = nowMs;
    strncpy(arr[idx].key, safe, sizeof(arr[idx].key) - 1U);
    return &arr[idx];
}

LoginThrottleResult LoginRateLimiter::checkAllowed(const char* username, const char* clientIp) {
    const hal::TimeMs nowMs = clock_.millis();

    if (globalBlockedUntilMs_ != 0UL && static_cast<int32_t>(nowMs - globalBlockedUntilMs_) < 0) {
        ++totalBlocked_;
        const uint32_t rem = (globalBlockedUntilMs_ - nowMs + 999UL) / 1000UL;
        return {false, static_cast<uint32_t>(rem > 0UL ? rem : 1UL), "global"};
    }

    const Bucket* cb = findConst(clientBuckets_, app_config::AUTH_LOGIN_RL_SLOTS, clientIp);
    if (cb != nullptr && cb->blockedUntilMs != 0UL &&
        static_cast<int32_t>(nowMs - cb->blockedUntilMs) < 0) {
        ++totalBlocked_;
        const uint32_t rem = (cb->blockedUntilMs - nowMs + 999UL) / 1000UL;
        return {false, static_cast<uint32_t>(rem > 0UL ? rem : 1UL), "client"};
    }

    const Bucket* ab = findConst(accountBuckets_, app_config::AUTH_LOGIN_RL_SLOTS, username);
    if (ab != nullptr && ab->blockedUntilMs != 0UL &&
        static_cast<int32_t>(nowMs - ab->blockedUntilMs) < 0) {
        ++totalBlocked_;
        const uint32_t rem = (ab->blockedUntilMs - nowMs + 999UL) / 1000UL;
        return {false, static_cast<uint32_t>(rem > 0UL ? rem : 1UL), "account"};
    }

    return {true, 0UL, nullptr};
}

void LoginRateLimiter::recordFailure(const char* username, const char* clientIp) {
    const hal::TimeMs nowMs = clock_.millis();
    ++totalFailures_;

    if (globalFailCount_ == 0U || (nowMs - globalWindowStartMs_) >= app_config::AUTH_LOGIN_WINDOW_MS) {
        globalWindowStartMs_ = nowMs;
        globalFailCount_     = 1U;
    } else {
        ++globalFailCount_;
        if (globalFailCount_ >= 20U) {
            globalBlockedUntilMs_ = nowMs + 30000UL;
        }
    }

    Bucket* cb = findOrAlloc(clientBuckets_, app_config::AUTH_LOGIN_RL_SLOTS, clientIp, nowMs);
    if ((nowMs - cb->windowStartMs) >= app_config::AUTH_LOGIN_WINDOW_MS) {
        cb->windowStartMs = nowMs;
        cb->failCount     = 0U;
    }
    if (cb->failCount < 255U) {
        ++cb->failCount;
    }
    const uint32_t cCool = computeCooldownSec(cb->failCount);
    if (cCool > 0UL) {
        cb->blockedUntilMs = nowMs + (cCool * 1000UL);
    }

    if (username != nullptr && username[0] != '\0') {
        Bucket* ab =
            findOrAlloc(accountBuckets_, app_config::AUTH_LOGIN_RL_SLOTS, username, nowMs);
        if ((nowMs - ab->windowStartMs) >= app_config::AUTH_LOGIN_WINDOW_MS) {
            ab->windowStartMs = nowMs;
            ab->failCount     = 0U;
        }
        if (ab->failCount < 255U) {
            ++ab->failCount;
        }
        const uint32_t aCool = computeCooldownSec(ab->failCount);
        if (aCool > 0UL) {
            ab->blockedUntilMs = nowMs + (aCool * 1000UL);
        }
    }
}

void LoginRateLimiter::recordSuccess(const char* username, const char* clientIp) {
    const hal::TimeMs nowMs = clock_.millis();
    Bucket* cb = findOrAlloc(clientBuckets_, app_config::AUTH_LOGIN_RL_SLOTS, clientIp, nowMs);
    cb->failCount      = 0U;
    cb->blockedUntilMs = 0UL;
    if (username != nullptr && username[0] != '\0') {
        Bucket* ab =
            findOrAlloc(accountBuckets_, app_config::AUTH_LOGIN_RL_SLOTS, username, nowMs);
        ab->failCount      = 0U;
        ab->blockedUntilMs = 0UL;
    }
}

bool LoginRateLimiter::isAnyThrottleActive() const {
    const hal::TimeMs nowMs = clock_.millis();
    if (globalBlockedUntilMs_ != 0UL && static_cast<int32_t>(nowMs - globalBlockedUntilMs_) < 0) {
        return true;
    }
    for (size_t i = 0U; i < app_config::AUTH_LOGIN_RL_SLOTS; ++i) {
        if (clientBuckets_[i].inUse && clientBuckets_[i].blockedUntilMs != 0UL &&
            static_cast<int32_t>(nowMs - clientBuckets_[i].blockedUntilMs) < 0) {
            return true;
        }
        if (accountBuckets_[i].inUse && accountBuckets_[i].blockedUntilMs != 0UL &&
            static_cast<int32_t>(nowMs - accountBuckets_[i].blockedUntilMs) < 0) {
            return true;
        }
    }
    return false;
}

size_t LoginRateLimiter::getActiveAccountSlots() const {
    size_t n = 0U;
    for (size_t i = 0U; i < app_config::AUTH_LOGIN_RL_SLOTS; ++i) {
        if (accountBuckets_[i].inUse) {
            ++n;
        }
    }
    return n;
}

size_t LoginRateLimiter::getActiveClientSlots() const {
    size_t n = 0U;
    for (size_t i = 0U; i < app_config::AUTH_LOGIN_RL_SLOTS; ++i) {
        if (clientBuckets_[i].inUse) {
            ++n;
        }
    }
    return n;
}

}  // namespace auth
}  // namespace tankview
