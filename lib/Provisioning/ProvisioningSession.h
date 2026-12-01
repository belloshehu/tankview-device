#ifndef TANKVIEW_PROVISIONING_SESSION_H
#define TANKVIEW_PROVISIONING_SESSION_H

#include <stddef.h>
#include <stdint.h>

#include "HalTypes.h"
#include "app_config.h"

namespace tankview {
namespace provisioning {

// Security-hardened, time-limited provisioning session (Phase 8 Sections 8 & 25).
// - Issues a fresh CSPRNG 16-char hex session token on every provisioning activation.
// - Enforces absolute session timeout (600 s), inactivity timeout (300 s), and per-minute
//   configuration attempt rate limiting (<= 10/min).
class ProvisioningSession {
public:
    ProvisioningSession();

    void begin(hal::TimeMs nowMs, uint32_t maxDurationSec = app_config::WIFI_PROVISIONING_TIMEOUT_SEC,
               uint32_t idleTimeoutSec = app_config::WIFI_PROVISIONING_IDLE_SEC);
    void end();

    void recordActivity(hal::TimeMs nowMs);
    bool isExpired(hal::TimeMs nowMs) const;
    uint32_t getRemainingSec(hal::TimeMs nowMs) const;

    // Constant-time token validation + per-minute rate limit check
    bool validateAuthorizedRequest(const char* presentedToken, hal::TimeMs nowMs,
                                   bool& outRateLimited);

    bool isActive() const { return active_; }
    const char* getSessionToken() const { return active_ ? token_ : ""; }
    uint32_t getRejectedAuthCount() const { return rejectedAuthCount_; }
    uint32_t getRateLimitedCount() const { return rateLimitedCount_; }

private:
    static void generateToken(char* outHex16);

    bool        active_;
    hal::TimeMs startMs_;
    hal::TimeMs lastActivityMs_;
    uint32_t    maxDurationSec_;
    uint32_t    idleTimeoutSec_;
    char        token_[17];  // 16 hex chars + NUL

    hal::TimeMs rateWindowStartMs_;
    uint8_t     attemptsInWindow_;
    uint32_t    rejectedAuthCount_;
    uint32_t    rateLimitedCount_;
};

}  // namespace provisioning
}  // namespace tankview

#endif  // TANKVIEW_PROVISIONING_SESSION_H
