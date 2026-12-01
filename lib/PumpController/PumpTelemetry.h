#ifndef TANKVIEW_PUMP_TELEMETRY_H
#define TANKVIEW_PUMP_TELEMETRY_H

#include <stdint.h>

#include "HalTypes.h"
#include "PumpCommand.h"
#include "PumpTypes.h"
#include "SafetyAuthorizer.h"
#include "SensorTypes.h"

namespace tankview {
namespace pump {

// Read-only telemetry snapshot prepared for GLCD, future Web Dashboard, BLE, and Mobile App.
struct PumpTelemetrySnapshot {
    sensors::SensorType           configuredPrimarySensor;
    sensors::SensorType           configuredSecondarySensor;
    sensors::SensorType           activeMeasurementSource;
    sensors::SensorHealthState    sensorHealth;
    sensors::CalibrationStatus    calibrationStatus;
    bool                          installationVerified;
    uint32_t                      configRevision;

    PumpMode                      operatingMode;
    PumpState                     pumpState;
    bool                          commandedRelayOn;
    bool                          physicalFeedbackAvailable;
    bool                          physicalPumpVerifiedRunning;

    uint32_t                      currentRuntimeSec;
    uint32_t                      previousRuntimeSec;
    uint32_t                      remainingPermittedRuntimeSec;
    uint32_t                      cooldownRemainingSec;
    uint32_t                      totalCommandedRuntimeSec;
    uint32_t                      totalStartCount;
    uint8_t                       startsInLastHour;

    PumpStopReason                lastStopReason;
    sensors::SensorFaultCode      activeSensorFault;
    safety::SafetyRejectionReason lastSafetyRejection;
    PumpCommandResultCode         lastStartRejection;
    bool                          faultLockoutActive;
    bool                          predictiveReady;
};

// Future Phase 7 PredictionEngine advisory hook (never overrides safety interlocks).
struct PredictiveRecommendation {
    bool     available;
    bool     recommendStart;
    uint32_t maxRecommendedDurationSec;
    float    confidencePct;
};

class IPredictionAdvisor {
public:
    virtual ~IPredictionAdvisor() = default;
    virtual bool isReady() const = 0;
    virtual PredictiveRecommendation evaluate() const = 0;
};

}  // namespace pump
}  // namespace tankview

#endif  // TANKVIEW_PUMP_TELEMETRY_H
