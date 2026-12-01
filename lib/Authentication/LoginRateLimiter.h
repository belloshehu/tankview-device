#ifndef TANKVIEW_LOGIN_RATE_LIMITER_H
#define TANKVIEW_LOGIN_RATE_LIMITER_H

#include <stddef.h>
#include <stdint.h>

#include "HalInterfaces.h"
#include "app_config.h"

namespace tankview {
namespace auth {

struct LoginThrottleResult {
    bool     allowed;
    uint32_t retryAfterSec;
    const char* scope;  // "account", "client", or "global"
};

// Bounded login attempt throttler (Phase 10 Section 23).
// - Per-account (8 LRU slots), per-client IP (8 LRU slots), and global auth workload limits.
// - Progressive cooldown (15 s -> max 300 s): NEVER causes permanent remote account lockout!
// - Unlimited submitted usernames/IPs cannot exhaust ESP32 RAM!
class LoginRateLimiter {
public:
    explicit LoginRateLimiter(const hal::IClock& clock);

    void reset();
    LoginThrottleResult checkAllowed(const char* username, const char* clientIp);
    void recordFailure(const char* username, const char* clientIp);
    void recordSuccess(const char* username, const char* clientIp);

    bool isAnyThrottleActive() const;
    uint32_t getTotalFailures() const { return totalFailures_; }
    uint32_t getTotalBlocked() const { return totalBlocked_; }
    size_t getActiveAccountSlots() const;
    size_t getActiveClientSlots() const;

private:
    struct Bucket {
        bool        inUse;
        char        key[40];
        hal::TimeMs lastSeenMs;
        hal::TimeMs windowStartMs;
        hal::TimeMs blockedUntilMs;
        uint8_t     failCount;
    };

    Bucket* findOrAlloc(Bucket* arr, size_t cap, const char* key, hal::TimeMs nowMs);
    const Bucket* findConst(const Bucket* arr, size_t cap, const char* key) const;
    uint32_t computeCooldownSec(uint8_t fails) const;

    const hal::IClock& clock_;
    Bucket             accountBuckets_[app_config::AUTH_LOGIN_RL_SLOTS];
    Bucket             clientBuckets_[app_config::AUTH_LOGIN_RL_SLOTS];
    hal::TimeMs        globalWindowStartMs_;
    uint16_t           globalFailCount_;
    hal::TimeMs        globalBlockedUntilMs_;
    uint32_t           totalFailures_;
    uint32_t           totalBlocked_;
};

}  // namespace auth
}  // namespace tankview

#endif  // TANKVIEW_LOGIN_RATE_LIMITER_H
