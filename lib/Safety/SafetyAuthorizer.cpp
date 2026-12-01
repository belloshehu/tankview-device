#include "SafetyAuthorizer.h"

namespace tankview {
namespace safety {

ProductionSafetyAuthorizer::ProductionSafetyAuthorizer()
    : emergencyStopped_(false), emergencyStopAtMs_(0U), installationVerified_(false) {}

SafetyAuthorizationResult ProductionSafetyAuthorizer::authorizeStart(
    const SafetyAuthorizationContext& ctx) const {
    if (emergencyStopped_) {
        return {false, SafetyRejectionReason::EMERGENCY_STOP_ACTIVE};
    }
    if (ctx.faultLockoutActive) {
        return {false, SafetyRejectionReason::FAULT_LOCKOUT_ACTIVE};
    }
    if (ctx.configInProgress) {
        return {false, SafetyRejectionReason::CONFIGURATION_IN_PROGRESS};
    }
    if (!ctx.configValid) {
        return {false, SafetyRejectionReason::INVALID_CONFIGURATION};
    }
    if (ctx.activeMeasurement != nullptr &&
        ctx.activeMeasurement->source == sensors::MeasurementSource::SIMULATED) {
        return {false, SafetyRejectionReason::SIMULATED_SOURCE_FORBIDDEN};
    }
    if (!installationVerified_ || !ctx.installationVerified) {
        return {false, SafetyRejectionReason::INSTALLATION_NOT_VERIFIED};
    }
    // Phase 4 mandate: physical pump activation remains prohibited until Phase 5 complete
    // SafetyManager and verified hardware safety interlocks are in place.
    return {false, SafetyRejectionReason::PRODUCTION_RELAY_PROHIBITED};
}

SafetyAuthorizationResult ProductionSafetyAuthorizer::authorizeContinueRunning(
    const SafetyAuthorizationContext& ctx) const {
    return authorizeStart(ctx);
}

void ProductionSafetyAuthorizer::triggerEmergencyStop(hal::TimeMs nowMs) {
    emergencyStopped_  = true;
    emergencyStopAtMs_ = nowMs;
}

bool ProductionSafetyAuthorizer::clearEmergencyStop(bool authorized) {
    if (!authorized) {
        return false;
    }
    emergencyStopped_ = false;
    return true;
}

SimulationSafetyAuthorizer::SimulationSafetyAuthorizer(bool installationVerified)
    : emergencyStopped_(false),
      emergencyStopAtMs_(0U),
      installationVerified_(installationVerified),
      externalInterlockFault_(false) {}

SafetyAuthorizationResult SimulationSafetyAuthorizer::evaluateCommon(
    const SafetyAuthorizationContext& ctx, bool checkingStart) const {
    // Hard barrier: SimulationSafetyAuthorizer MUST NEVER authorize a physical hardware relay.
    if (ctx.isPhysicalRelay) {
        return {false, SafetyRejectionReason::PRODUCTION_RELAY_PROHIBITED};
    }
    if (emergencyStopped_) {
        return {false, SafetyRejectionReason::EMERGENCY_STOP_ACTIVE};
    }
    if (externalInterlockFault_) {
        return {false, SafetyRejectionReason::HARDWARE_INTERLOCK_UNVERIFIED};
    }
    if (ctx.faultLockoutActive) {
        return {false, SafetyRejectionReason::FAULT_LOCKOUT_ACTIVE};
    }
    if (ctx.configInProgress) {
        return {false, SafetyRejectionReason::CONFIGURATION_IN_PROGRESS};
    }
    if (!ctx.configValid) {
        return {false, SafetyRejectionReason::INVALID_CONFIGURATION};
    }
    if (!installationVerified_ || !ctx.installationVerified) {
        return {false, SafetyRejectionReason::INSTALLATION_NOT_VERIFIED};
    }
    if (ctx.runtimeLimitExceeded) {
        return {false, SafetyRejectionReason::MAX_RUNTIME_EXCEEDED};
    }
    if (checkingStart && ctx.restartDelayActive) {
        return {false, SafetyRejectionReason::RESTART_DELAY_ACTIVE};
    }
    if (ctx.consistencyStatus == sensors::ConsistencyStatus::DISCREPANCY_CONFIRMED &&
        ctx.unresolvedDisagreement) {
        return {false, SafetyRejectionReason::CRITICAL_SENSOR_DISAGREEMENT};
    }
    if (ctx.activeMeasurement == nullptr) {
        return {false, SafetyRejectionReason::SENSOR_UNAVAILABLE};
    }
    if (ctx.activeMeasurement->health == sensors::SensorHealthState::CALIBRATION_REQUIRED) {
        return {false, SafetyRejectionReason::CALIBRATION_REQUIRED};
    }
    if (ctx.activeMeasurement->health == sensors::SensorHealthState::STALE) {
        return {false, SafetyRejectionReason::SENSOR_STALE};
    }
    if (!ctx.activeMeasurement->measurementValid) {
        return {false, SafetyRejectionReason::SENSOR_UNAVAILABLE};
    }
    return {true, SafetyRejectionReason::NONE};
}

SafetyAuthorizationResult SimulationSafetyAuthorizer::authorizeStart(
    const SafetyAuthorizationContext& ctx) const {
    return evaluateCommon(ctx, true);
}

SafetyAuthorizationResult SimulationSafetyAuthorizer::authorizeContinueRunning(
    const SafetyAuthorizationContext& ctx) const {
    return evaluateCommon(ctx, false);
}

void SimulationSafetyAuthorizer::triggerEmergencyStop(hal::TimeMs nowMs) {
    emergencyStopped_  = true;
    emergencyStopAtMs_ = nowMs;
}

bool SimulationSafetyAuthorizer::clearEmergencyStop(bool authorized) {
    if (!authorized) {
        return false;
    }
    emergencyStopped_ = false;
    return true;
}

}  // namespace safety
}  // namespace tankview
