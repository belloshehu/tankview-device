#ifndef TANKVIEW_SAFETY_POLICY_H
#define TANKVIEW_SAFETY_POLICY_H

#include <stdint.h>

#include "FaultManager.h"
#include "FillingProgressEvaluator.h"
#include "app_config.h"

namespace tankview {
namespace safety {

// Configurable Phase 5 safety thresholds & invariants.
// Mandatory production locks and hard runtime limits cannot be weakened via config.
struct SafetyPolicyConfig {
    bool                               productionPhysicalRelayAllowed;  // MUST remain false in Phase 7
    bool                               predictiveActivationAllowed;     // MUST remain false in prod
    bool                               allowSimulatedOperation;         // True ONLY in isolated sim/tests
    bool                               simulationPredictiveAllowed;     // True ONLY in sim w/ !isPhysicalRelay

    diagnostics::FillingProgressConfig filling;
    fault::AutoRetryConfig             autoRetry;                       // Disabled by default

    uint8_t                            sensorFaultConfirmCount;
    uint8_t                            sensorFaultRecoveryCount;
    uint8_t                            floatMaxSwitchesPerMinute;
    float                              pressureMaxStepJumpPct;
    uint32_t                           unexpectedResetCooldownSec;
    uint32_t                           degradedMaxRuntimeSec;           // Conservative cap in DEGRADED
    uint32_t                           defaultMuteDurationSec;

    static SafetyPolicyConfig createProductionDefault() {
        SafetyPolicyConfig cfg{};
        cfg.productionPhysicalRelayAllowed = false;
        cfg.predictiveActivationAllowed    = false;
        cfg.allowSimulatedOperation        = false;
        cfg.simulationPredictiveAllowed    = false;
        cfg.filling                        = diagnostics::FillingProgressConfig::createDefault();
        cfg.autoRetry                      = {false, 2U, 120UL};
        cfg.sensorFaultConfirmCount        = app_config::FAULT_DEFAULT_CONFIRM_COUNT;
        cfg.sensorFaultRecoveryCount       = app_config::FAULT_DEFAULT_RECOVERY_COUNT;
        cfg.floatMaxSwitchesPerMinute      = app_config::FLOAT_MAX_SWITCHES_PER_MIN;
        cfg.pressureMaxStepJumpPct         = app_config::PRESSURE_MAX_STEP_JUMP_PCT;
        cfg.unexpectedResetCooldownSec     = app_config::UNEXPECTED_RESET_COOLDOWN_SEC;
        cfg.degradedMaxRuntimeSec          = 900UL;  // 15 min conservative cap when degraded
        cfg.defaultMuteDurationSec         = app_config::BUZZER_MUTE_DEFAULT_SEC;
        return cfg;
    }

    static SafetyPolicyConfig createSimulationDefault() {
        SafetyPolicyConfig cfg      = createProductionDefault();
        cfg.allowSimulatedOperation = true;
        return cfg;
    }

    bool validate() const {
        // Phase 5 invariant: physical relay & predictive activation remain disabled.
        if (productionPhysicalRelayAllowed || predictiveActivationAllowed) {
            return false;
        }
        if (degradedMaxRuntimeSec == 0UL ||
            degradedMaxRuntimeSec > app_config::PUMP_HARD_MAX_RUNTIME_SEC) {
            return false;
        }
        if (floatMaxSwitchesPerMinute < 2U) {
            return false;
        }
        if (pressureMaxStepJumpPct < 5.0f || pressureMaxStepJumpPct > 100.0f) {
            return false;
        }
        return true;
    }
};

}  // namespace safety
}  // namespace tankview

#endif  // TANKVIEW_SAFETY_POLICY_H
