#ifndef TANKVIEW_FAULT_EVENTS_H
#define TANKVIEW_FAULT_EVENTS_H

#include <stddef.h>
#include <stdint.h>

#include "FaultCode.h"
#include "FaultTypes.h"
#include "HalTypes.h"
#include "PumpTypes.h"
#include "SensorTypes.h"
#include "app_config.h"

namespace tankview {
namespace fault {

// All 14 safety event types (Phase 5 Section 22).
enum class SafetyEventType : uint8_t {
    FAULT_DETECTED = 0,
    FAULT_SEVERITY_CHANGED,
    FAULT_CONFIRMED,
    FAULT_ACKNOWLEDGED,
    FAULT_CLEARED,
    SAFETY_AUTH_DENIED,
    EMERGENCY_SHUTDOWN_REQUESTED,
    PUMP_SHUTDOWN_COMMANDED,
    LOCKOUT_ENTERED,
    LOCKOUT_CLEARED,
    RECOVERY_ATTEMPTED,
    RECOVERY_REJECTED,
    UNEXPECTED_RESET_DETECTED,
    CONFIG_SAFETY_VALIDATION_FAILED
};

inline const char* safetyEventTypeToStr(SafetyEventType t) {
    switch (t) {
        case SafetyEventType::FAULT_DETECTED:
            return "FAULT_DET";
        case SafetyEventType::FAULT_SEVERITY_CHANGED:
            return "SEV_CHG";
        case SafetyEventType::FAULT_CONFIRMED:
            return "FAULT_CONF";
        case SafetyEventType::FAULT_ACKNOWLEDGED:
            return "FAULT_ACK";
        case SafetyEventType::FAULT_CLEARED:
            return "FAULT_CLR";
        case SafetyEventType::SAFETY_AUTH_DENIED:
            return "AUTH_DENY";
        case SafetyEventType::EMERGENCY_SHUTDOWN_REQUESTED:
            return "ESTOP_REQ";
        case SafetyEventType::PUMP_SHUTDOWN_COMMANDED:
            return "PUMP_STOP";
        case SafetyEventType::LOCKOUT_ENTERED:
            return "LOCK_IN";
        case SafetyEventType::LOCKOUT_CLEARED:
            return "LOCK_CLR";
        case SafetyEventType::RECOVERY_ATTEMPTED:
            return "REC_TRY";
        case SafetyEventType::RECOVERY_REJECTED:
            return "REC_DENY";
        case SafetyEventType::UNEXPECTED_RESET_DETECTED:
            return "UNEXP_RST";
        case SafetyEventType::CONFIG_SAFETY_VALIDATION_FAILED:
            return "CFG_FAIL";
        default:
            return "UNKNOWN";
    }
}

struct SafetyEventRecord {
    uint32_t                   eventId;
    SafetyEventType            type;
    FaultCode                  faultCode;
    FaultSeverity              severity;
    FaultConfidence            confidence;
    hal::TimeMs                timestampMs;
    uint32_t                   configRevision;
    uint32_t                   sessionId;
    bool                       simulated;

    // Embedded sensor & pump snapshot context for Phase 6 persistence & diagnostics
    sensors::SensorType        activeSensorType;
    sensors::SensorHealthState sensorHealth;
    bool                       sensorLevelValid;
    float                      sensorLevelPct;
    pump::PumpState            pumpState;
    uint32_t                   pumpRuntimeSec;
    const char*                detail;
};

// Bounded circular safety event log with rate limiting for repetitive events.
class SafetyEventLog {
public:
    SafetyEventLog()
        : head_(0U),
          count_(0U),
          nextEventId_(1U),
          overflowCount_(0U),
          rateLimitMs_(app_config::SAFETY_EVENT_RATE_LIMIT_MS),
          lastType_(SafetyEventType::FAULT_DETECTED),
          lastCode_(FaultCode::NONE),
          lastPushMs_(0U),
          hasLast_(false) {}

    void setRateLimitMs(hal::TimeMs ms) { rateLimitMs_ = ms; }

    bool push(SafetyEventRecord rec, bool bypassRateLimit = false) {
        if (!bypassRateLimit && hasLast_ && rec.type == lastType_ && rec.faultCode == lastCode_ &&
            (rec.timestampMs - lastPushMs_) < rateLimitMs_) {
            return false;  // Rate-limited duplicate burst
        }
        rec.eventId = nextEventId_++;
        if (count_ >= app_config::SAFETY_EVENT_QUEUE_SIZE) {
            ++overflowCount_;
        } else {
            ++count_;
        }
        events_[head_] = rec;
        head_          = (head_ + 1U) % app_config::SAFETY_EVENT_QUEUE_SIZE;
        lastType_      = rec.type;
        lastCode_      = rec.faultCode;
        lastPushMs_    = rec.timestampMs;
        hasLast_       = true;
        return true;
    }

    size_t count() const { return count_; }
    uint32_t overflowCount() const { return overflowCount_; }
    uint32_t totalLogged() const { return nextEventId_ - 1U; }

    // indexFromNewest == 0 returns the most recent event
    const SafetyEventRecord* latest(size_t indexFromNewest = 0U) const {
        if (indexFromNewest >= count_) {
            return nullptr;
        }
        const size_t idx = (head_ + app_config::SAFETY_EVENT_QUEUE_SIZE - 1U - indexFromNewest) %
                           app_config::SAFETY_EVENT_QUEUE_SIZE;
        return &events_[idx];
    }

    void clear() {
        head_    = 0U;
        count_   = 0U;
        hasLast_ = false;
    }

private:
    SafetyEventRecord events_[app_config::SAFETY_EVENT_QUEUE_SIZE];
    size_t            head_;
    size_t            count_;
    uint32_t          nextEventId_;
    uint32_t          overflowCount_;
    hal::TimeMs       rateLimitMs_;
    SafetyEventType   lastType_;
    FaultCode         lastCode_;
    hal::TimeMs       lastPushMs_;
    bool              hasLast_;
};

}  // namespace fault
}  // namespace tankview

#endif  // TANKVIEW_FAULT_EVENTS_H
