#ifndef TANKVIEW_RATE_LIMITER_H
#define TANKVIEW_RATE_LIMITER_H

#include <stddef.h>
#include <stdint.h>

#include "HalInterfaces.h"
#include "app_config.h"

namespace tankview {
namespace ratelimit {

enum class RateLimitCategory : uint8_t {
    RL_HTTP_GENERAL = 0,
    RL_CONFIG_MUTATION,
    RL_HISTORY_QUERY,
    RL_WIFI_SCAN,
    RL_WS_CONNECT,
    RL_WS_SUBSCRIBE,
    RL_MALFORMED_REQUEST,
    RL_COUNT
};

struct RateLimitConfig {
    uint32_t windowMs;
    uint16_t maxPerWindow[static_cast<size_t>(RateLimitCategory::RL_COUNT)];

    static RateLimitConfig createDefault();
};

struct RateLimitResult {
    bool     allowed;
    uint16_t remaining;
    uint32_t retryAfterSec;
};

// Bounded fixed-slot per-client sliding-window rate limiter (Phase 9 Section 33).
// - Uses fixed RATE_LIMIT_CLIENT_SLOTS (8) with LRU eviction so unlimited client IPs
//   can NEVER consume unbounded RAM!
// - Internal safety shutdown actions NEVER pass through this limiter.
class RateLimiter {
public:
    explicit RateLimiter(const hal::IClock& clock,
                         const RateLimitConfig& cfg = RateLimitConfig::createDefault());

    void configure(const RateLimitConfig& cfg) { cfg_ = cfg; }
    void reset();

    RateLimitResult checkAndConsume(const char* clientKey, RateLimitCategory category);

    uint32_t getTotalRejected() const { return totalRejected_; }
    size_t getActiveClientCount() const;

private:
    struct ClientSlot {
        bool        inUse;
        char        key[40];
        hal::TimeMs lastSeenMs;
        hal::TimeMs windowStartMs[static_cast<size_t>(RateLimitCategory::RL_COUNT)];
        uint16_t    counts[static_cast<size_t>(RateLimitCategory::RL_COUNT)];
    };

    ClientSlot* findOrAllocateSlot(const char* clientKey, hal::TimeMs nowMs);

    const hal::IClock& clock_;
    RateLimitConfig    cfg_;
    ClientSlot         slots_[app_config::RATE_LIMIT_CLIENT_SLOTS];
    uint32_t           totalRejected_;
};

}  // namespace ratelimit
}  // namespace tankview

#endif  // TANKVIEW_RATE_LIMITER_H
