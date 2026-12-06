#ifndef TANKVIEW_PUMP_CONTROLLER_H
#define TANKVIEW_PUMP_CONTROLLER_H

#include <stddef.h>
#include <stdint.h>

#include "HalInterfaces.h"
#include "PumpCommand.h"
#include "PumpConfiguration.h"
#include "PumpEvents.h"
#include "PumpSession.h"
#include "PumpTelemetry.h"
#include "PumpTypes.h"
#include "SafetyAuthorizer.h"
#include "SensorManager.h"

namespace tankview {
namespace pump {

// Sole application-level owner of the pump relay (IRelay).
// Implements deterministic pump FSM, mode management, sensor-specific control strategies
// (Float switch, Resistive reed, HX710B pressure, Sensorless), priority command arbitration,
// monotonic runtime/cooldown/rapid-cycling limits, fault lockout, and pumping session records.
class PumpController {
public:
    PumpController(hal::IRelay& pumpRelay, const hal::IClock& clock,
                   const sensors::SensorManager& sensorManager,
                   safety::ISafetyAuthorizer& safetyAuthorizer,
                   bool isPhysicalRelay = true);

    bool init(const PumpConfiguration& config, PumpMode initialMode = PumpMode::OFF,
              uint32_t configRevision = 1U);

    // Non-blocking periodic state machine & command queue execution.
    void tick();

    // Command submission (enqueue for priority arbitration or immediate execute for E-stop).
    PumpCommandResult submitCommand(const PumpCommand& cmd);

    // Immediate non-blockable emergency deactivation path (cannot be blocked by queue).
    void emergencyStop(PumpCommandSource source = PumpCommandSource::SAFETY_MANAGER,
                       const char* reason = "emergency_stop");

    // Transactional hooks invoked exclusively by SensorConfigurationService during safe switching.
    bool enterConfigurationPending(const char* reason = "sensor_switch");
    bool exitConfigurationPending(const PumpConfiguration& newPumpConfig, uint32_t newRevision,
                                  bool configValid);

    // Phase 17 maintenance/OTA/recovery inhibit: cancels pending starts, safely deactivates relay
    // without creating a false E-stop lockout, preserves any pre-existing lockout, never auto-starts.
    bool enterMaintenanceInhibit(const char* reason = "firmware_update") {
        return enterConfigurationPending(reason);
    }
    bool exitMaintenanceInhibit() {
        return exitConfigurationPending(config_, configRevision_, configValid_);
    }
    bool isMaintenanceInhibited() const {
        return state_ == PumpState::CONFIGURATION_PENDING;
    }

    // Future Phase 7 advisory hook (remains disabled / NOT_READY during Phase 4).
    void attachPredictionAdvisor(const IPredictionAdvisor* advisor) { predictionAdvisor_ = advisor; }

    void setInstallationVerified(bool verified);
    bool isInstallationVerified() const { return installationVerified_; }

    PumpState getState() const { return state_; }
    PumpMode getMode() const { return mode_; }
    bool isRelayCommandedOn() const { return relay_.isEnergized(); }
    PumpStopReason getLastStopReason() const { return lastStopReason_; }
    PumpCommandResultCode getLastStartRejection() const { return lastStartRejection_; }
    safety::SafetyRejectionReason getLastSafetyRejection() const { return lastSafetyRejection_; }
    const PumpConfiguration& getConfig() const { return config_; }
    uint32_t getConfigRevision() const { return configRevision_; }

    // Monotonic runtime queries (rollover-safe)
    uint32_t getCurrentRuntimeSec() const;
    uint32_t getRemainingPermittedRuntimeSec() const;
    uint32_t getCooldownRemainingSec() const;
    uint8_t getStartsInLastHour() const;

    PumpTelemetrySnapshot getTelemetrySnapshot() const;
    const PumpSessionHistory& getSessionHistory() const { return sessionHistory_; }

    bool hasEvents() const { return !eventQueue_.empty(); }
    bool popEvent(PumpEvent& outEvent) { return eventQueue_.pop(outEvent); }
    void clearEvents() { eventQueue_.clear(); }

private:
    enum class AutoControlDecision : uint8_t {
        HOLD = 0,
        DEMAND_START,
        DEMAND_STOP,
        SENSOR_UNSAFE_STOP
    };

    PumpCommandResult executeCommand(const PumpCommand& cmd, hal::TimeMs nowMs);
    PumpCommandResult handleStartRequest(const PumpCommand& cmd, hal::TimeMs nowMs);
    PumpCommandResult handleStopRequest(const PumpCommand& cmd, hal::TimeMs nowMs,
                                        PumpStopReason reason);
    PumpCommandResult handleSetMode(const PumpCommand& cmd, hal::TimeMs nowMs);
    PumpCommandResult handleResetFault(const PumpCommand& cmd, hal::TimeMs nowMs);

    AutoControlDecision evaluateAutomaticStrategy(PumpStopReason& outStopReason) const;
    bool hasSupplementaryHighStop() const;
    safety::SafetyAuthorizationContext buildSafetyContext(bool isManual, hal::TimeMs nowMs) const;
    PumpCommandResultCode mapSafetyRejection(safety::SafetyRejectionReason r) const;

    void transitionTo(PumpState nextState, PumpTransitionReason reason, hal::TimeMs nowMs);
    void commandRelayOff(PumpStopReason reason, hal::TimeMs nowMs, bool enterLockout);
    bool commandRelayOn(hal::TimeMs nowMs);
    void beginSession(hal::TimeMs nowMs, PumpCommandSource src, PumpTransitionReason startReason);
    void finalizeSession(hal::TimeMs nowMs, PumpStopReason stopReason, bool normalCompletion);

    void recordStartTimestamp(hal::TimeMs nowMs);
    void pruneStartWindow(hal::TimeMs nowMs);
    bool isDuplicateCommand(uint32_t commandId) const;
    void rememberCommandId(uint32_t commandId);
    void emitEvent(PumpEventType type, hal::TimeMs nowMs, PumpStopReason stopReason = PumpStopReason::NONE,
                   PumpCommandResultCode res = PumpCommandResultCode::ACCEPTED, uint32_t val = 0U);

    hal::IRelay&                  relay_;
    const hal::IClock&            clock_;
    const sensors::SensorManager& sensorManager_;
    safety::ISafetyAuthorizer&    safety_;
    const IPredictionAdvisor*     predictionAdvisor_;
    bool                          isPhysicalRelay_;

    PumpConfiguration             config_;
    bool                          configValid_;
    bool                          installationVerified_;
    uint32_t                      configRevision_;

    PumpMode                      mode_;
    PumpState                     state_;
    PumpState                     preConfigState_;
    PumpStopReason                lastStopReason_;
    PumpCommandResultCode         lastStartRejection_;
    safety::SafetyRejectionReason lastSafetyRejection_;

    hal::TimeMs                   stateEnteredMs_;
    hal::TimeMs                   runStartMs_;
    hal::TimeMs                   lastStopMs_;
    bool                          hasStoppedBefore_;
    uint32_t                      activeMaxRuntimeSec_;
    uint32_t                      previousRuntimeSec_;
    uint32_t                      totalCommandedRuntimeSec_;
    uint32_t                      dailyRuntimeSec_;
    hal::TimeMs                   dailyWindowStartMs_;
    uint32_t                      totalStartCount_;

    // Start/stop confirmation debounce timers
    bool                          autoStartConfirmActive_;
    hal::TimeMs                   autoStartConfirmSinceMs_;
    bool                          autoStopConfirmActive_;
    hal::TimeMs                   autoStopConfirmSinceMs_;
    PumpCommandSource             pendingStartSource_;
    uint32_t                      pendingManualDurationSec_;

    // Rolling 1-hour start timestamps (anti-rapid-cycling)
    hal::TimeMs                   startWindowMs_[app_config::PUMP_START_WINDOW_CAPACITY];
    size_t                        startWindowCount_;

    // Recent command IDs for duplicate start rejection
    uint32_t                      recentCmdIds_[8];
    size_t                        recentCmdHead_;

    // Active session tracking
    bool                          sessionActive_;
    uint32_t                      nextSessionId_;
    PumpSessionRecord             currentSession_;
    PumpSessionHistory            sessionHistory_;

    PumpCommandQueue              commandQueue_;
    PumpEventQueue                eventQueue_;
};

}  // namespace pump
}  // namespace tankview

#endif  // TANKVIEW_PUMP_CONTROLLER_H
