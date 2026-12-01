#include "RateLimiter.h"

#include <string.h>

namespace tankview {
namespace ratelimit {

RateLimitConfig RateLimitConfig::createDefault() {
    RateLimitConfig c{};
    c.windowMs = app_config::RATE_LIMIT_WINDOW_MS;
    c.maxPerWindow[static_cast<size_t>(RateLimitCategory::RL_HTTP_GENERAL)] =
        app_config::RATE_LIMIT_HTTP_PER_MIN;
    c.maxPerWindow[static_cast<size_t>(RateLimitCategory::RL_CONFIG_MUTATION)] =
        app_config::RATE_LIMIT_MUTATION_PER_MIN;
    c.maxPerWindow[static_cast<size_t>(RateLimitCategory::RL_HISTORY_QUERY)] =
        app_config::RATE_LIMIT_HISTORY_PER_MIN;
    c.maxPerWindow[static_cast<size_t>(RateLimitCategory::RL_WIFI_SCAN)] =
        app_config::RATE_LIMIT_SCAN_PER_MIN;
    c.maxPerWindow[static_cast<size_t>(RateLimitCategory::RL_WS_CONNECT)] =
        app_config::RATE_LIMIT_WS_CONNECT_PER_MIN;
    c.maxPerWindow[static_cast<size_t>(RateLimitCategory::RL_WS_SUBSCRIBE)] =
        app_config::RATE_LIMIT_WS_SUB_PER_MIN;
    c.maxPerWindow[static_cast<size_t>(RateLimitCategory::RL_MALFORMED_REQUEST)] =
        app_config::RATE_LIMIT_MALFORMED_PER_MIN;
    return c;
}

RateLimiter::RateLimiter(const hal::IClock& clock, const RateLimitConfig& cfg)
    : clock_(clock), cfg_(cfg), totalRejected_(0UL) {
    reset();
}

void RateLimiter::reset() {
    memset(slots_, 0, sizeof(slots_));
    totalRejected_ = 0UL;
}

RateLimiter::ClientSlot* RateLimiter::findOrAllocateSlot(const char* clientKey, hal::TimeMs nowMs) {
    const char* safeKey = (clientKey != nullptr && clientKey[0] != '\0') ? clientKey : "unknown";

    size_t freeIdx    = app_config::RATE_LIMIT_CLIENT_SLOTS;
    size_t oldestIdx  = 0U;
    hal::TimeMs oldestAge = 0UL;

    for (size_t i = 0U; i < app_config::RATE_LIMIT_CLIENT_SLOTS; ++i) {
        if (slots_[i].inUse) {
            if (strcmp(slots_[i].key, safeKey) == 0) {
                slots_[i].lastSeenMs = nowMs;
                return &slots_[i];
            }
            const hal::TimeMs age = nowMs - slots_[i].lastSeenMs;
            if (age >= oldestAge) {
                oldestAge = age;
                oldestIdx = i;
            }
        } else if (freeIdx == app_config::RATE_LIMIT_CLIENT_SLOTS) {
            freeIdx = i;
        }
    }

    const size_t targetIdx = (freeIdx < app_config::RATE_LIMIT_CLIENT_SLOTS) ? freeIdx : oldestIdx;
    ClientSlot& slot       = slots_[targetIdx];
    memset(&slot, 0, sizeof(slot));
    slot.inUse      = true;
    slot.lastSeenMs = nowMs;
    strncpy(slot.key, safeKey, sizeof(slot.key) - 1U);
    return &slot;
}

RateLimitResult RateLimiter::checkAndConsume(const char* clientKey, RateLimitCategory category) {
    const size_t catIdx = static_cast<size_t>(category);
    if (catIdx >= static_cast<size_t>(RateLimitCategory::RL_COUNT)) {
        return {false, 0U, 60UL};
    }

    const hal::TimeMs nowMs = clock_.millis();
    ClientSlot* slot        = findOrAllocateSlot(clientKey, nowMs);
    const uint16_t limit    = cfg_.maxPerWindow[catIdx];
    if (limit == 0U) {
        ++totalRejected_;
        return {false, 0U, 60UL};
    }

    if (slot->counts[catIdx] == 0U || (nowMs - slot->windowStartMs[catIdx]) >= cfg_.windowMs) {
        slot->windowStartMs[catIdx] = nowMs;
        slot->counts[catIdx]        = 1U;
        return {true, static_cast<uint16_t>(limit - 1U), 0UL};
    }

    if (slot->counts[catIdx] >= limit) {
        ++totalRejected_;
        const hal::TimeMs elapsed = nowMs - slot->windowStartMs[catIdx];
        const uint32_t remMs      = (elapsed < cfg_.windowMs) ? (cfg_.windowMs - elapsed) : 1000UL;
        const uint32_t retrySec   = (remMs + 999UL) / 1000UL;
        const uint32_t clamped    = (retrySec == 0UL) ? 1UL : retrySec;
        return {false, 0U, clamped};
    }

    ++slot->counts[catIdx];
    return {true, static_cast<uint16_t>(limit - slot->counts[catIdx]), 0UL};
}

size_t RateLimiter::getActiveClientCount() const {
    size_t n = 0U;
    for (size_t i = 0U; i < app_config::RATE_LIMIT_CLIENT_SLOTS; ++i) {
        if (slots_[i].inUse) {
            ++n;
        }
    }
    return n;
}

}  // namespace ratelimit
}  // namespace tankview
