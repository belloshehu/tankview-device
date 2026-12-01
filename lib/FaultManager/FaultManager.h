#ifndef TANKVIEW_FAULT_MANAGER_H
#define TANKVIEW_FAULT_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#include "FaultCode.h"
#include "FaultEvents.h"
#include "FaultRecord.h"
#include "FaultResponsePolicy.h"
#include "FaultTypes.h"
#include "HalTypes.h"
#include "PumpTypes.h"
#include "SensorTypes.h"
#include "app_config.h"

namespace tankview {
namespace fault {

struct FaultContextSnapshot {
    uint32_t                   configRevision;
    uint32_t                   sessionId;
    bool                       simulated;
    sensors::SensorType        activeSensorType;
    sensors::SensorHealthState sensorHealth;
    bool                       sensorLevelValid;
    float                      sensorLevelPct;
    pump::PumpState            pumpState;
    uint32_t                   pumpRuntimeSec;
};

struct AutoRetryConfig {
    bool     enabled;              // Strictly false by default (Section 18)
    uint8_t  maxRetries;           // Bounded retries before escalating to lockout
    uint32_t retryCooldownSec;
};

// Centralized bounded-memory Fault Manager.
// Separates active faults from historical faults, decouples severity from confidence,
// enforces confirmation/recovery thresholds, prevents acknowledgement from clearing active
// unsafe conditions, and logs structured rate-limited safety events.
class FaultManager {
public:
    FaultManager();

    void resetAll();

    void setAutoRetryConfig(const AutoRetryConfig& cfg) { autoRetry_ = cfg; }
    const AutoRetryConfig& getAutoRetryConfig() const { return autoRetry_; }
    FaultResponsePolicyTable& getPolicyTable() { return policy_; }
    const FaultResponsePolicyTable& getPolicyTable() const { return policy_; }

    // Raise or update a fault immediately (preserves firstOccurrenceMs, updates lastOccurrenceMs).
    uint32_t raiseFault(FaultCode code, FaultSeverity severity, FaultConfidence confidence,
                        FaultSource source, hal::TimeMs nowMs, const FaultContextSnapshot& ctx,
                        float evidenceVal = 0.0f, float evidenceAux = 0.0f,
                        const char* evidenceText = nullptr);

    // Filtered observation with configurable confirmation & recovery thresholds.
    // Critical faults bypass confirmation delay immediately.
    void observeCondition(FaultCode code, bool conditionPresent, FaultSeverity severity,
                          FaultConfidence confidence, FaultSource source, hal::TimeMs nowMs,
                          const FaultContextSnapshot& ctx,
                          uint8_t confirmCount = app_config::FAULT_DEFAULT_CONFIRM_COUNT,
                          uint8_t recoveryCount = app_config::FAULT_DEFAULT_RECOVERY_COUNT,
                          float evidenceVal = 0.0f, const char* evidenceText = nullptr);

    // Mark triggering condition cleared. Auto-clears non-latched non-ack INFO/WARN faults;
    // latched/lockout faults become recoveryEligible = true awaiting controlled reset.
    void markConditionCleared(FaultCode code, hal::TimeMs nowMs, const FaultContextSnapshot& ctx);

    // Acknowledging NEVER clears an active unsafe condition (Section 18).
    bool acknowledgeFault(uint32_t faultId, hal::TimeMs nowMs, const FaultContextSnapshot& ctx);
    size_t acknowledgeAllActive(hal::TimeMs nowMs, const FaultContextSnapshot& ctx);

    // Clears active faults that are recoveryEligible (and acknowledged if required).
    // Returns number of faults cleared. Active unrecovered faults remain active.
    size_t clearEligibleFaults(bool authorized, hal::TimeMs nowMs, const FaultContextSnapshot& ctx);

    // Optional bounded auto-retry for recoverable non-critical transient faults (disabled by default).
    bool tryAutoRetry(hal::TimeMs nowMs, const FaultContextSnapshot& ctx);
    uint8_t getAutoRetryCount() const { return autoRetryCount_; }

    // Direct structured safety event logging (e.g., auth denied, E-stop, lockout, reset)
    void logSafetyEvent(SafetyEventType type, FaultCode code, FaultSeverity sev,
                        FaultConfidence conf, hal::TimeMs nowMs, const FaultContextSnapshot& ctx,
                        const char* detail, bool bypassRateLimit = true);

    // Active fault queries
    size_t getActiveCount() const { return activeCount_; }
    const FaultRecord* getActiveFault(size_t index) const;
    const FaultRecord* findActiveByCode(FaultCode code) const;
    const FaultRecord* findActiveById(uint32_t faultId) const;
    const FaultRecord* getHighestPriorityActiveFault() const;

    bool hasActiveFault(FaultCode code) const { return findActiveByCode(code) != nullptr; }
    bool hasAnyActiveFault() const { return activeCount_ > 0U; }
    bool hasActiveLockoutFault() const;
    bool hasActiveStopPumpFault() const;
    bool hasActiveInhibitStartFault() const;
    bool hasUnacknowledgedCriticalFault() const;
    bool areAllLockoutFaultsRecoveryEligible() const;
    FaultSeverity getHighestActiveSeverity() const;
    FaultConfidence getHighestActiveConfidence() const;
    FaultRecoveryAction getRequiredRecoveryAction() const;

    // Historical fault queries (archived after clearing)
    size_t getHistoryCount() const { return historyCount_; }
    const FaultRecord* getHistoryLatest(size_t indexFromNewest = 0U) const;

    // Event log queries
    const SafetyEventLog& getEventLog() const { return eventLog_; }
    SafetyEventLog& getEventLog() { return eventLog_; }

private:
    struct ConditionTracker {
        FaultCode code;
        uint8_t   failStreak;
        uint8_t   clearStreak;
        bool      inUse;
    };

    FaultRecord* findActiveMutable(FaultCode code);
    ConditionTracker* findOrCreateTracker(FaultCode code);
    void archiveAndRemoveActive(size_t idx, hal::TimeMs nowMs, const FaultContextSnapshot& ctx);
    SafetyEventRecord makeEvent(SafetyEventType type, FaultCode code, FaultSeverity sev,
                                FaultConfidence conf, hal::TimeMs nowMs,
                                const FaultContextSnapshot& ctx, const char* detail) const;

    FaultResponsePolicyTable policy_;
    AutoRetryConfig          autoRetry_;
    uint8_t                  autoRetryCount_;
    hal::TimeMs              lastAutoRetryMs_;

    FaultRecord              active_[app_config::FAULT_MAX_ACTIVE];
    size_t                   activeCount_;

    FaultRecord              history_[app_config::FAULT_HISTORY_SIZE];
    size_t                   historyHead_;
    size_t                   historyCount_;

    ConditionTracker         trackers_[app_config::FAULT_MAX_ACTIVE];
    uint32_t                 nextFaultId_;
    SafetyEventLog           eventLog_;
};

}  // namespace fault
}  // namespace tankview

#endif  // TANKVIEW_FAULT_MANAGER_H
