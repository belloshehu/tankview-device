#ifndef TANKVIEW_SENSOR_HEALTH_H
#define TANKVIEW_SENSOR_HEALTH_H

#include <stdint.h>

#include "HalTypes.h"
#include "SensorTypes.h"
#include "app_config.h"

namespace tankview {
namespace sensors {

struct SensorHealthThresholds {
    uint8_t     faultConfirmFailures;      // Consecutive failures before FAULTY
    uint8_t     recoveryConfirmSuccesses;  // Consecutive valid samples to recover FAULTY -> HEALTHY
    hal::TimeMs staleTimeoutMs;            // Age after which measurement becomes STALE
    uint8_t     degradedWarningCount;      // Consecutive degraded/noisy warnings
};

struct SensorHealthMetrics {
    SensorHealthState state;
    SensorFaultCode   lastFault;
    bool              faultConfirmed;
    bool              calibrationValid;
    bool              isStable;
    bool              hasEverSucceeded;
    uint32_t          successCount;
    uint32_t          failureCount;
    uint32_t          consecutiveFailures;
    uint32_t          consecutiveSuccesses;
    uint32_t          commErrorCount;
    uint32_t          discrepancyCount;
    uint32_t          recoveryCount;
    hal::TimeMs       lastSuccessMs;
    hal::TimeMs       lastUpdateMs;
    hal::TimeMs       measurementAgeMs;
};

// Structured health state machine for an individual water-level sensor.
// Guarantees:
//  - Invalid readings are excluded immediately from trusted outputs by callers.
//  - Single transient failures do not immediately latch FAULTY unless immediateSafetyFault=true.
//  - Recovering from FAULTY requires recoveryConfirmSuccesses consecutive valid readings.
class SensorHealthTracker {
public:
    SensorHealthTracker();

    void configure(const SensorHealthThresholds& thresholds);
    void reset(SensorHealthState initialState = SensorHealthState::UNCONFIGURED);

    void setInitializing();
    void setCalibrationStatus(CalibrationStatus status);
    void setUnavailable(SensorFaultCode fault = SensorFaultCode::COMM_FAILURE);

    void recordSuccess(hal::TimeMs nowMs, bool stable, bool degraded = false,
                       SensorFaultCode warningCode = SensorFaultCode::NONE);

    void recordFailure(hal::TimeMs nowMs, SensorFaultCode fault, bool isCommError = false,
                       bool immediateConfirm = false);

    void recordSuspect(hal::TimeMs nowMs, SensorFaultCode suspectFault);
    void recordDiscrepancy(hal::TimeMs nowMs);
    void clearDiscrepancy();

    // Periodic freshness check; transitions healthy/degraded/suspect to STALE when expired.
    bool evaluateFreshness(hal::TimeMs nowMs);

    SensorHealthState getState() const { return metrics_.state; }
    const SensorHealthMetrics& getMetrics() const { return metrics_; }
    const SensorHealthThresholds& getThresholds() const { return thresholds_; }
    bool isTrusted() const;

private:
    SensorHealthThresholds thresholds_;
    SensorHealthMetrics    metrics_;
    bool                   discrepancyActive_;
};

}  // namespace sensors
}  // namespace tankview

#endif  // TANKVIEW_SENSOR_HEALTH_H
