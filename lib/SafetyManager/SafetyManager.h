#ifndef TANKVIEW_SAFETY_MANAGER_H
#define TANKVIEW_SAFETY_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#include "DryRunProtectionInterface.h"
#include "FaultManager.h"
#include "FillingProgressEvaluator.h"
#include "HalInterfaces.h"
#include "HardwareCapabilityRegistry.h"
#include "PredictiveSafetyInterface.h"
#include "PumpFeedbackInterface.h"
#include "PumpTelemetry.h"
#include "SafetyAuthorizer.h"
#include "SafetyDecision.h"
#include "SafetyPolicy.h"
#include "SafetyState.h"
#include "SafetyTelemetry.h"
#include "SensorManager.h"
#include "SystemHealthMonitor.h"

namespace tankview {
namespace safety {

// Immediate shutdown callback (deactivation ONLY — SafetyManager can NEVER energize a pump).
using ImmediateShutdownFn = void (*)(void* userCtx, const char* reason);

struct SafetyEvaluationInput {
    pump::PumpTelemetrySnapshot pumpTelemetry;
    uint32_t                    activeSessionId;
    bool                        configValid;
    bool                        configCorrupted;
    bool                        storageError;
    bool                        configInProgress;
    uint32_t                    configuredMaxRuntimeSec;
    uint8_t                     configuredMaxStartsPerHour;
};

// Centralized Phase 5 Safety and Fault Management engine.
// Implements ISafetyAuthorizer for seamless PumpController integration while adding:
//   - 7 deterministic SafetyStates + structured SafetyDecision
//   - Integrated FaultManager (active vs. historical, severity vs. confidence, rate-limited events)
//   - Sensor-specific policies (Float, Reed, HX710B Pressure, Disagreement, Overflow, Sensorless)
//   - Resolution-aware FillingProgressEvaluator
//   - Future-ready DryRun & PumpFeedback interfaces (honestly reporting UNAVAILABLE without HW)
//   - SystemHealthMonitor integration (reset reason, loop deadlines, heap, watchdog)
//   - Future PredictiveSafetyInterface (strictly disabled in Phase 5)
//   - Strict separation between simulated testing and physical production relay (locked OFF)
class SafetyManager : public ISafetyAuthorizer {
public:
    SafetyManager(const hal::IClock& clock, const sensors::SensorManager& sensorManager,
                  syshealth::SystemHealthMonitor* systemHealth = nullptr,
                  const diagnostics::IDryRunEvidenceProvider* dryRunProvider = nullptr,
                  const diagnostics::IPumpFeedbackProvider* feedbackProvider = nullptr,
                  const hal::HardwareCapabilityRegistry* capabilityRegistry = nullptr,
                  bool isSimulationInstance = false);

    bool init(const SafetyPolicyConfig& policy = SafetyPolicyConfig::createProductionDefault());

    // Bind immediate pump deactivation handler (e.g. PumpController::emergencyStop).
    void setImmediateShutdownHandler(ImmediateShutdownFn fn, void* userCtx);

    // Deterministic periodic safety supervision cycle.
    SafetyDecision evaluate(const SafetyEvaluationInput& input);

    // ISafetyAuthorizer contract (consulted by PumpController before start & during pumping)
    SafetyAuthorizationResult authorizeStart(const SafetyAuthorizationContext& ctx) const override;
    SafetyAuthorizationResult authorizeContinueRunning(
        const SafetyAuthorizationContext& ctx) const override;

    void triggerEmergencyStop(hal::TimeMs nowMs) override;
    bool clearEmergencyStop(bool authorized) override;
    bool isEmergencyStopped() const override { return emergencyStopped_; }
    bool isLockoutActive() const override;
    bool requestFaultReset(bool authorized) override;
    uint32_t getMaxPermittedRuntimeSec(uint32_t configuredMaxSec) const override;

    bool isPhysicalActivationPermitted() const override { return false; }
    bool isInstallationVerified() const override { return installationVerified_; }
    void setInstallationVerified(bool verified) override { installationVerified_ = verified; }

    // Phase 17: Deterministic maintenance/OTA/recovery pump-start inhibit (non-bypassable).
    void setMaintenanceInhibit(bool active) { maintenanceInhibited_ = active; }
    bool isMaintenanceInhibited() const { return maintenanceInhibited_; }

    // Operator fault acknowledgement (NEVER clears active unsafe condition)
    bool acknowledgeFault(uint32_t faultId);
    size_t acknowledgeAllActiveFaults();

    // Future Phase 7 Predictive Engine safety boundary (always disabled in Phase 5)
    PredictiveAuthorizationResult evaluatePredictiveProposal(
        const PredictivePumpingProposal& proposal) const;

    // External incident reporting hooks (e.g., from SensorConfigurationService / HardwareInit)
    void reportConfigurationCorruption(uint32_t configRevision);
    void reportStorageFailure(uint32_t configRevision);
    void reportDisplayCommError();

    // Read-only state, decision, telemetry & sub-component accessors
    SafetyState getSafetyState() const { return state_; }
    const SafetyDecision& getLastDecision() const { return lastDecision_; }
    SafetyTelemetrySnapshot getTelemetrySnapshot() const;
    const fault::FaultManager& getFaultManager() const { return faultManager_; }
    fault::FaultManager& getFaultManager() { return faultManager_; }
    const SafetyPolicyConfig& getPolicy() const { return policy_; }
    uint32_t getLastShutdownLatencyUs() const { return lastShutdownLatencyUs_; }
    uint32_t getRestartRestrictionRemainingSec() const;

private:
    fault::FaultContextSnapshot buildFaultCtx(const SafetyEvaluationInput& in) const;
    void evaluateSystemHealth(const SafetyEvaluationInput& in, hal::TimeMs nowMs,
                              const fault::FaultContextSnapshot& fctx);
    void evaluateConfigAndStorage(const SafetyEvaluationInput& in, hal::TimeMs nowMs,
                                  const fault::FaultContextSnapshot& fctx);
    void evaluateSensorsAndOverflow(const SafetyEvaluationInput& in, hal::TimeMs nowMs,
                                    const fault::FaultContextSnapshot& fctx,
                                    bool& outHighOverflowActive, bool& outSecondaryFallback);
    void evaluateFillingAndRuntime(const SafetyEvaluationInput& in, hal::TimeMs nowMs,
                                   const fault::FaultContextSnapshot& fctx);
    void evaluateDryRunAndFeedback(const SafetyEvaluationInput& in, hal::TimeMs nowMs,
                                   const fault::FaultContextSnapshot& fctx);
    void invokeImmediateShutdown(hal::TimeMs nowMs, const fault::FaultContextSnapshot& fctx,
                                 const char* reason);

    const hal::IClock&                          clock_;
    const sensors::SensorManager&               sensorManager_;
    syshealth::SystemHealthMonitor*             systemHealth_;
    const diagnostics::IDryRunEvidenceProvider* dryRunProvider_;
    const diagnostics::IPumpFeedbackProvider*   feedbackProvider_;
    const hal::HardwareCapabilityRegistry*      capabilityRegistry_;
    bool                                        isSimulationInstance_;

    SafetyPolicyConfig                          policy_;
    fault::FaultManager                         faultManager_;
    diagnostics::FillingProgressEvaluator       fillingEvaluator_;

    ImmediateShutdownFn                         shutdownFn_;
    void*                                       shutdownCtx_;

    bool                                        initialized_;
    bool                                        installationVerified_;
    bool                                        emergencyStopped_;
    bool                                        inShutdownCallback_;
    bool                                        recoveryPending_;
    bool                                        maintenanceInhibited_;
    bool                                        lastConfigValid_;
    bool                                        overflowHighActive_;
    bool                                        secondaryFallbackActive_;
    uint32_t                                    lastConfiguredMaxRuntimeSec_;
    uint32_t                                    lastConfigRevision_;

    hal::TimeMs                                 restartRestrictionStartMs_;
    uint32_t                                    restartRestrictionSec_;
    bool                                        restartRestrictionActive_;

    // Float switching frequency & pressure step-jump trackers
    bool                                        hasLastFloatState_;
    bool                                        lastFloatState_;
    hal::TimeMs                                 floatTransitionsMs_[16];
    size_t                                      floatTransitionCount_;
    bool                                        hasLastPressureLevel_;
    float                                       lastPressureLevelPct_;

    SafetyState                                 state_;
    SafetyDecision                              lastDecision_;
    uint32_t                                    lastShutdownLatencyUs_;
    mutable fault::FaultContextSnapshot         lastFaultCtx_;
};

}  // namespace safety
}  // namespace tankview

#endif  // TANKVIEW_SAFETY_MANAGER_H
