#include "SecurityAuditService.h"

#include <string.h>

namespace tankview {
namespace auth {

SecurityAuditService::SecurityAuditService(const hal::IClock& clock,
                                           const timesvc::TimeService* timeSvc)
    : clock_(clock),
      timeSvc_(timeSvc),
      head_(0U),
      count_(0U),
      nextId_(1UL),
      totalRecorded_(0UL),
      suppressed_(0UL),
      lastRateLimitedType_(SecurityAuditEventType::AUDIT_LOGIN_FAILED),
      lastRateLimitedMs_(0UL) {
    memset(ring_, 0, sizeof(ring_));
}

void SecurityAuditService::recordEvent(SecurityAuditEventType type, uint32_t userId,
                                       const char* sourceIf, bool success, const char* detail,
                                       bool bypassRateLimit) {
    const hal::TimeMs nowMs = clock_.millis();
    const bool isHighVolume = (type == SecurityAuditEventType::AUDIT_LOGIN_FAILED ||
                               type == SecurityAuditEventType::AUDIT_UNAUTHORIZED_API ||
                               type == SecurityAuditEventType::AUDIT_UNAUTHORIZED_WS ||
                               type == SecurityAuditEventType::AUDIT_RATE_LIMITED);
    if (!bypassRateLimit && isHighVolume && type == lastRateLimitedType_ &&
        lastRateLimitedMs_ != 0UL &&
        (nowMs - lastRateLimitedMs_) < app_config::AUTH_AUDIT_RATE_LIMIT_MS) {
        ++suppressed_;
        return;
    }
    if (isHighVolume) {
        lastRateLimitedType_ = type;
        lastRateLimitedMs_   = nowMs;
    }

    if (count_ >= app_config::AUTH_AUDIT_CAPACITY) {
        head_ = (head_ + 1U) % app_config::AUTH_AUDIT_CAPACITY;
        --count_;
    }
    const size_t idx          = (head_ + count_) % app_config::AUTH_AUDIT_CAPACITY;
    SecurityAuditRecord& rec  = ring_[idx];
    memset(&rec, 0, sizeof(rec));
    rec.eventId     = nextId_++;
    rec.type        = type;
    rec.userId      = userId;
    rec.monotonicMs = nowMs;
    rec.success     = success;
    if (timeSvc_ != nullptr) {
        const timesvc::TimeStampRecord ts = timeSvc_->now();
        rec.bootId                        = ts.bootId;
        rec.timeValidity                  = ts.validity;
        rec.wallEpochSec                  = ts.hasValidWallClock() ? ts.wallClockEpochSec : 0ULL;
    } else {
        rec.bootId       = 1UL;
        rec.timeValidity = timesvc::TimeValidity::UNSYNCHRONIZED;
    }
    strncpy(rec.sourceInterface, (sourceIf != nullptr) ? sourceIf : "local",
            sizeof(rec.sourceInterface) - 1U);
    if (detail != nullptr) {
        strncpy(rec.detail, detail, sizeof(rec.detail) - 1U);
    }
    ++count_;
    ++totalRecorded_;
}

const SecurityAuditRecord* SecurityAuditService::getLatest(size_t indexFromNewest) const {
    if (indexFromNewest >= count_) {
        return nullptr;
    }
    const size_t offset = count_ - 1U - indexFromNewest;
    const size_t idx    = (head_ + offset) % app_config::AUTH_AUDIT_CAPACITY;
    return &ring_[idx];
}

}  // namespace auth
}  // namespace tankview
