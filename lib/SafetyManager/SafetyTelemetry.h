#ifndef TANKVIEW_SAFETY_TELEMETRY_H
#define TANKVIEW_SAFETY_TELEMETRY_H

#include <stddef.h>
#include <stdint.h>

#include "DryRunProtectionInterface.h"
#include "FaultCode.h"
#include "FaultTypes.h"
#include "HalTypes.h"
#include "PumpFeedbackInterface.h"
#include "ResetReason.h"
#include "SafetyAuthorizer.h"
#include "SafetyState.h"
#include "SensorTypes.h"
#include "SystemHealthMonitor.h"

namespace tankview {
namespace safety {

// Read-only safety telemetry snapshot (Phase 5 Section 26).
// Copy-by-value POD prepared for GLCD, future Web Dashboard, BLE & Mobile App.
struct SafetyTelemetrySnapshot {
    SafetyState                    safetyState;
    bool                           startAuthorized;
    bool                           continueRunningAuthorized;
    bool                           shutdownRequired;
    bool                           lockoutActive;
    bool                           recoveryEligible;
    SafetyRejectionReason          rejectionReason;
    fault::FaultRecoveryAction     requiredRecoveryAction;

    size_t                         activeFaultCount;
    fault::FaultCode               highestFaultCode;
    fault::FaultSeverity           highestFaultSeverity;
    fault::FaultConfidence         highestFaultConfidence;
    bool                           highestFaultAcknowledged;
    const char*                    highestFaultCorrectiveAction;

    sensors::SensorHealthState     activeSensorHealth;
    uint32_t                       maxPermittedRuntimeSec;
    uint32_t                       restartRestrictionRemainingSec;

    // Explicit hardware protection availability (never faked!)
    bool                           independentOverflowHwAvailable;
    bool                           dryRunHwAvailable;
    diagnostics::DryRunStatus      dryRunStatus;
    bool                           contactorFeedbackAvailable;
    bool                           electricalSensingAvailable;
    diagnostics::PumpFeedbackState pumpFeedbackState;
    bool                           physicalRelayActivationPermitted;
    bool                           predictiveActivationPermitted;

    // System health & diagnostics
    syshealth::SystemResetReason   lastResetReason;
    uint32_t                       freeHeapBytes;
    uint32_t                       minFreeHeapBytes;
    uint32_t                       lastLoopDurationUs;
    uint32_t                       maxLoopDurationUs;
    uint32_t                       missedLoopDeadlines;
    bool                           watchdogEnabled;
    uint32_t                       lastShutdownLatencyUs;
    hal::TimeMs                    lastDecisionTimestampMs;
};

}  // namespace safety
}  // namespace tankview

#endif  // TANKVIEW_SAFETY_TELEMETRY_H
