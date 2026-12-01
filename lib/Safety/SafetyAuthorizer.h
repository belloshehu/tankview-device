#ifndef TANKVIEW_SAFETY_AUTHORIZER_H
#define TANKVIEW_SAFETY_AUTHORIZER_H

#include <stdint.h>

#include "HalTypes.h"
#include "SensorConsistency.h"
#include "SensorMeasurement.h"
#include "SensorTypes.h"

namespace tankview {
namespace safety {

enum class SafetyRejectionReason : uint8_t {
    NONE = 0,
    PRODUCTION_RELAY_PROHIBITED,
    INSTALLATION_NOT_VERIFIED,
    SIMULATED_SOURCE_FORBIDDEN,
    INVALID_CONFIGURATION,
    SENSOR_UNAVAILABLE,
    SENSOR_STALE,
    CALIBRATION_REQUIRED,
    CRITICAL_SENSOR_DISAGREEMENT,
    MAX_RUNTIME_EXCEEDED,
    RESTART_DELAY_ACTIVE,
    EMERGENCY_STOP_ACTIVE,
    CONFIGURATION_IN_PROGRESS,
    FAULT_LOCKOUT_ACTIVE,
    HARDWARE_INTERLOCK_UNVERIFIED
};

inline const char* safetyRejectionToStr(SafetyRejectionReason reason) {
    switch (reason) {
        case SafetyRejectionReason::NONE:
            return "OK";
        case SafetyRejectionReason::PRODUCTION_RELAY_PROHIBITED:
            return "PROD_PROHIBITED";
        case SafetyRejectionReason::INSTALLATION_NOT_VERIFIED:
            return "INSTALL_UNVERIF";
        case SafetyRejectionReason::SIMULATED_SOURCE_FORBIDDEN:
            return "SIM_FORBIDDEN";
        case SafetyRejectionReason::INVALID_CONFIGURATION:
            return "INVALID_CFG";
        case SafetyRejectionReason::SENSOR_UNAVAILABLE:
            return "SENSOR_UNAVAIL";
        case SafetyRejectionReason::SENSOR_STALE:
            return "SENSOR_STALE";
        case SafetyRejectionReason::CALIBRATION_REQUIRED:
            return "CAL_REQUIRED";
        case SafetyRejectionReason::CRITICAL_SENSOR_DISAGREEMENT:
            return "SENSOR_DISAGREE";
        case SafetyRejectionReason::MAX_RUNTIME_EXCEEDED:
            return "MAX_RUNTIME";
        case SafetyRejectionReason::RESTART_DELAY_ACTIVE:
            return "COOLDOWN";
        case SafetyRejectionReason::EMERGENCY_STOP_ACTIVE:
            return "ESTOP_ACTIVE";
        case SafetyRejectionReason::CONFIGURATION_IN_PROGRESS:
            return "CFG_PENDING";
        case SafetyRejectionReason::FAULT_LOCKOUT_ACTIVE:
            return "FAULT_LOCKOUT";
        case SafetyRejectionReason::HARDWARE_INTERLOCK_UNVERIFIED:
            return "HW_INTERLOCK";
        default:
            return "DENIED";
    }
}

struct SafetyAuthorizationContext {
    bool                           configValid;
    bool                           installationVerified;
    bool                           configInProgress;
    bool                           faultLockoutActive;
    bool                           restartDelayActive;
    bool                           runtimeLimitExceeded;
    bool                           isManualRequest;
    bool                           isPhysicalRelay;
    const sensors::SensorMeasurement* activeMeasurement;
    sensors::ConsistencyStatus     consistencyStatus;
    bool                           unresolvedDisagreement;
};

struct SafetyAuthorizationResult {
    bool                  permitted;
    SafetyRejectionReason reason;
};

// Foundational Phase 4 safety authorization contract (expanded into full SafetyManager in Phase 5).
class ISafetyAuthorizer {
public:
    virtual ~ISafetyAuthorizer() = default;

    virtual SafetyAuthorizationResult authorizeStart(const SafetyAuthorizationContext& ctx) const = 0;
    virtual SafetyAuthorizationResult authorizeContinueRunning(
        const SafetyAuthorizationContext& ctx) const = 0;

    virtual void triggerEmergencyStop(hal::TimeMs nowMs) = 0;
    virtual bool clearEmergencyStop(bool authorized) = 0;
    virtual bool isEmergencyStopped() const = 0;

    // Phase 5 extensions (backwards-compatible defaults for Phase 4 authorizers)
    virtual bool isLockoutActive() const { return isEmergencyStopped(); }
    virtual bool requestFaultReset(bool authorized) { return clearEmergencyStop(authorized); }
    virtual uint32_t getMaxPermittedRuntimeSec(uint32_t configuredMaxSec) const {
        return configuredMaxSec;
    }

    virtual bool isPhysicalActivationPermitted() const = 0;
    virtual bool isInstallationVerified() const = 0;
    virtual void setInstallationVerified(bool verified) = 0;
};

// Default NON-PERMISSIVE production safety policy for Phase 4.
// Strictly prohibits physical relay activation until Phase 5 SafetyManager & hardware
// safety interlocks are implemented and verified, and unconditionally blocks SIMULATED data.
class ProductionSafetyAuthorizer : public ISafetyAuthorizer {
public:
    ProductionSafetyAuthorizer();

    SafetyAuthorizationResult authorizeStart(const SafetyAuthorizationContext& ctx) const override;
    SafetyAuthorizationResult authorizeContinueRunning(
        const SafetyAuthorizationContext& ctx) const override;

    void triggerEmergencyStop(hal::TimeMs nowMs) override;
    bool clearEmergencyStop(bool authorized) override;
    bool isEmergencyStopped() const override { return emergencyStopped_; }

    bool isPhysicalActivationPermitted() const override { return false; }
    bool isInstallationVerified() const override { return installationVerified_; }
    void setInstallationVerified(bool verified) override { installationVerified_ = verified; }

private:
    bool        emergencyStopped_;
    hal::TimeMs emergencyStopAtMs_;
    bool        installationVerified_;
};

// Isolated simulation/host-test safety authorizer.
// NEVER bound to physical Esp32Relay; refuses ctx.isPhysicalRelay == true!
class SimulationSafetyAuthorizer : public ISafetyAuthorizer {
public:
    explicit SimulationSafetyAuthorizer(bool installationVerified = true);

    SafetyAuthorizationResult authorizeStart(const SafetyAuthorizationContext& ctx) const override;
    SafetyAuthorizationResult authorizeContinueRunning(
        const SafetyAuthorizationContext& ctx) const override;

    void triggerEmergencyStop(hal::TimeMs nowMs) override;
    bool clearEmergencyStop(bool authorized) override;
    bool isEmergencyStopped() const override { return emergencyStopped_; }

    bool isPhysicalActivationPermitted() const override { return false; }
    bool isInstallationVerified() const override { return installationVerified_; }
    void setInstallationVerified(bool verified) override { installationVerified_ = verified; }

    void setSimulatedInterlockFault(bool faultActive) { externalInterlockFault_ = faultActive; }
    bool isSimulatedInterlockFault() const { return externalInterlockFault_; }

private:
    SafetyAuthorizationResult evaluateCommon(const SafetyAuthorizationContext& ctx,
                                             bool checkingStart) const;

    bool        emergencyStopped_;
    hal::TimeMs emergencyStopAtMs_;
    bool        installationVerified_;
    bool        externalInterlockFault_;
};

}  // namespace safety
}  // namespace tankview

#endif  // TANKVIEW_SAFETY_AUTHORIZER_H
