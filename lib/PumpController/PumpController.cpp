#include "PumpController.h"

#include <string.h>

namespace tankview {
namespace pump {

namespace {
constexpr uint32_t kOneHourMs = 3600000UL;
constexpr uint32_t kOneDayMs = 86400000UL;
} // namespace

PumpController::PumpController(hal::IRelay &pumpRelay, const hal::IClock &clock,
                               const sensors::SensorManager &sensorManager,
                               safety::ISafetyAuthorizer &safetyAuthorizer,
                               bool isPhysicalRelay)
    : relay_(pumpRelay), clock_(clock), sensorManager_(sensorManager),
      safety_(safetyAuthorizer), predictionAdvisor_(nullptr),
      isPhysicalRelay_(isPhysicalRelay),
      config_(PumpConfiguration::createSafeDefault()), configValid_(false),
      installationVerified_(false), configRevision_(1U), mode_(PumpMode::OFF),
      state_(PumpState::INITIALIZING), preConfigState_(PumpState::IDLE),
      lastStopReason_(PumpStopReason::NONE),
      lastStartRejection_(PumpCommandResultCode::ACCEPTED),
      lastSafetyRejection_(safety::SafetyRejectionReason::NONE),
      stateEnteredMs_(0U), runStartMs_(0U), lastStopMs_(0U),
      hasStoppedBefore_(false),
      activeMaxRuntimeSec_(app_config::PUMP_DEFAULT_MAX_RUNTIME_SEC),
      previousRuntimeSec_(0U), totalCommandedRuntimeSec_(0U),
      dailyRuntimeSec_(0U), dailyWindowStartMs_(0U), totalStartCount_(0U),
      autoStartConfirmActive_(false), autoStartConfirmSinceMs_(0U),
      autoStopConfirmActive_(false), autoStopConfirmSinceMs_(0U),
      pendingStartSource_(PumpCommandSource::AUTOMATIC_CONTROLLER),
      pendingManualDurationSec_(0U), startWindowCount_(0U), recentCmdHead_(0U),
      sessionActive_(false), nextSessionId_(1U), currentSession_{},
      sessionHistory_(), commandQueue_(), eventQueue_() {
  memset(startWindowMs_, 0, sizeof(startWindowMs_));
  memset(recentCmdIds_, 0, sizeof(recentCmdIds_));
}

bool PumpController::init(const PumpConfiguration &config, PumpMode initialMode,
                          uint32_t configRevision) {
  const hal::TimeMs nowMs = clock_.millis();

  // Safety invariant: always force relay OFF on initialization / power
  // restoration.
  relay_.initSafeOff();
  relay_.forceOff();

  config_ = config;
  configRevision_ = configRevision;

  const sensors::SensorSystemConfiguration &sc = sensorManager_.getConfig();
  const calibration::ReedCalibrationTable *reedCal =
      (sc.primaryType == sensors::SensorType::RESISTIVE_REED)
          ? &sc.reedConfig.calibration
          : nullptr;
  configValid_ = (config_.validateForSensor(sc.primaryType, sc.floatConfig,
                                            reedCal) == PumpConfigError::NONE);

  // Never restore PREDICTIVE mode in Phase 4, and never immediately energize
  // relay on boot.
  if (initialMode == PumpMode::PREDICTIVE) {
    mode_ = PumpMode::OFF;
  } else if (config_.powerRestorePolicy == PowerRestorePolicy::STAY_OFF_SAFE) {
    mode_ =
        (initialMode == PumpMode::AUTOMATIC || initialMode == PumpMode::MANUAL)
            ? initialMode
            : PumpMode::OFF;
  } else {
    mode_ = initialMode;
  }

  commandQueue_.clear();
  autoStartConfirmActive_ = false;
  autoStopConfirmActive_ = false;
  dailyWindowStartMs_ = nowMs;
  dailyRuntimeSec_ = 0U;

  // Enforce restart cooldown on boot if policy requires delayed restart.
  hasStoppedBefore_ = true;
  lastStopMs_ = nowMs;

  if (!configValid_) {
    lastStopReason_ = PumpStopReason::CONFIGURATION_INVALID;
    transitionTo(PumpState::FAULT_LOCKOUT,
                 PumpTransitionReason::CRITICAL_FAULT_TRIP, nowMs);
    emitEvent(PumpEventType::FAULT_LOCKOUT_ENTERED, nowMs,
              PumpStopReason::CONFIGURATION_INVALID);
    return false;
  }

  if (safety_.isEmergencyStopped() || safety_.isLockoutActive()) {
    lastStopReason_ = safety_.isEmergencyStopped()
                          ? PumpStopReason::EMERGENCY_STOP
                          : PumpStopReason::SAFETY_INTERLOCK;
    transitionTo(PumpState::FAULT_LOCKOUT,
                 PumpTransitionReason::EMERGENCY_SHUTDOWN, nowMs);
    return false;
  }

  if (mode_ == PumpMode::OFF) {
    transitionTo(PumpState::STATE_DISABLED, PumpTransitionReason::INIT_COMPLETE,
                 nowMs);
  } else {
    transitionTo(PumpState::IDLE, PumpTransitionReason::INIT_COMPLETE, nowMs);
  }
  return true;
}

void PumpController::setInstallationVerified(bool verified) {
  installationVerified_ = verified;
  safety_.setInstallationVerified(verified);
}

void PumpController::emitEvent(PumpEventType type, hal::TimeMs nowMs,
                               PumpStopReason stopReason,
                               PumpCommandResultCode res, uint32_t val) {
  eventQueue_.push({type, state_, mode_, stopReason, res,
                    sensorManager_.getConfig().primaryType, nowMs, val});
}

void PumpController::transitionTo(PumpState nextState,
                                  PumpTransitionReason reason,
                                  hal::TimeMs nowMs) {
  (void)reason;
  if (state_ == nextState) {
    return;
  }
  state_ = nextState;
  stateEnteredMs_ = nowMs;
  emitEvent(PumpEventType::STATE_CHANGED, nowMs, lastStopReason_,
            PumpCommandResultCode::ACCEPTED, static_cast<uint32_t>(nextState));
}

bool PumpController::commandRelayOn(hal::TimeMs nowMs) {
  const hal::HalStatus st = relay_.setEnergized(true);
  if (st != hal::HalStatus::OK || !relay_.isEnergized()) {
    relay_.forceOff();
    return false;
  }
  runStartMs_ = nowMs;
  ++totalStartCount_;
  recordStartTimestamp(nowMs);
  emitEvent(PumpEventType::RELAY_ACTIVATION_COMMANDED, nowMs);
  return true;
}

void PumpController::commandRelayOff(PumpStopReason reason, hal::TimeMs nowMs,
                                     bool enterLockout) {
  const bool wasRunning =
      (state_ == PumpState::RUNNING || relay_.isEnergized());
  relay_.forceOff();
  autoStartConfirmActive_ = false;
  autoStopConfirmActive_ = false;
  lastStopReason_ = reason;

  if (wasRunning) {
    const uint32_t elapsedSec = (nowMs - runStartMs_) / 1000UL;
    previousRuntimeSec_ = elapsedSec;
    totalCommandedRuntimeSec_ += elapsedSec;
    dailyRuntimeSec_ += elapsedSec;
    lastStopMs_ = nowMs;
    hasStoppedBefore_ = true;
    emitEvent(PumpEventType::RELAY_DEACTIVATION_COMMANDED, nowMs, reason,
              PumpCommandResultCode::ACCEPTED, elapsedSec);

    const bool normal = (reason == PumpStopReason::TARGET_LEVEL_REACHED ||
                         reason == PumpStopReason::FLOAT_SWITCH_STOP ||
                         reason == PumpStopReason::MANUAL_STOP);
    finalizeSession(nowMs, reason, normal);
  }

  if (enterLockout) {
    commandQueue_.cancelPendingStarts();
    transitionTo(PumpState::FAULT_LOCKOUT,
                 PumpTransitionReason::CRITICAL_FAULT_TRIP, nowMs);
    emitEvent(PumpEventType::FAULT_LOCKOUT_ENTERED, nowMs, reason);
  } else if (state_ == PumpState::CONFIGURATION_PENDING) {
    // Remain in CONFIGURATION_PENDING until service completes.
  } else if (wasRunning) {
    transitionTo(PumpState::STOPPING, PumpTransitionReason::STOP_CONDITION_MET,
                 nowMs);
    transitionTo(PumpState::COOLDOWN, PumpTransitionReason::RELAY_DEENERGIZED,
                 nowMs);
    emitEvent(PumpEventType::COOLDOWN_STARTED, nowMs, reason,
              PumpCommandResultCode::ACCEPTED, config_.minRestartIntervalSec);
  } else if (mode_ == PumpMode::OFF) {
    transitionTo(PumpState::STATE_DISABLED, PumpTransitionReason::MODE_SET_OFF,
                 nowMs);
  } else if (state_ == PumpState::START_PENDING) {
    transitionTo(PumpState::IDLE, PumpTransitionReason::START_ABORTED, nowMs);
  }
}

void PumpController::beginSession(hal::TimeMs nowMs, PumpCommandSource src,
                                  PumpTransitionReason startReason) {
  const sensors::SensorMeasurement &m = sensorManager_.getActiveMeasurement();
  currentSession_ = PumpSessionRecord{};
  currentSession_.sessionId = nextSessionId_++;
  currentSession_.startTimestampMs = nowMs;
  currentSession_.wallClockValid = false; // No RTC wall-clock bound in Phase 4
  currentSession_.operatingMode = mode_;
  currentSession_.commandSource = src;
  currentSession_.configuredPrimarySensor =
      sensorManager_.getConfig().primaryType;
  currentSession_.activeMeasurementSource = m.sensorType;
  currentSession_.sensorConfigRevision = configRevision_;
  currentSession_.startReason = startReason;
  currentSession_.stopReason = PumpStopReason::NONE;
  currentSession_.startLevelPct = m.waterLevelPct;
  currentSession_.startUncertaintyPct = m.uncertaintyPct;
  currentSession_.startFloatActive = m.thresholdReached;
  currentSession_.sensorHealthAtStart = m.health;
  currentSession_.simulatedSession =
      (m.source == sensors::MeasurementSource::SIMULATED);
  currentSession_.physicalOperationVerified =
      false; // No contactor/flow feedback wired yet
  sessionActive_ = true;
  emitEvent(PumpEventType::SESSION_STARTED, nowMs, PumpStopReason::NONE,
            PumpCommandResultCode::ACCEPTED, currentSession_.sessionId);
}

void PumpController::finalizeSession(hal::TimeMs nowMs,
                                     PumpStopReason stopReason,
                                     bool normalCompletion) {
  if (!sessionActive_) {
    return;
  }
  const sensors::SensorMeasurement &m = sensorManager_.getActiveMeasurement();
  currentSession_.stopTimestampMs = nowMs;
  currentSession_.monotonicDurationMs =
      nowMs - currentSession_.startTimestampMs;
  currentSession_.stopReason = stopReason;
  currentSession_.endLevelPct = m.waterLevelPct;
  currentSession_.endUncertaintyPct = m.uncertaintyPct;
  currentSession_.endFloatActive = m.thresholdReached;
  currentSession_.sensorHealthAtStop = m.health;
  currentSession_.normalCompletion = normalCompletion;

  if (m.sensorType != currentSession_.activeMeasurementSource &&
      m.sensorType != sensors::SensorType::NONE) {
    currentSession_.sensorSourceChanged = true;
  }
  if (stopReason == PumpStopReason::SENSOR_FAILURE ||
      stopReason == PumpStopReason::SENSOR_STALE ||
      stopReason == PumpStopReason::SENSOR_DISAGREEMENT ||
      stopReason == PumpStopReason::EMERGENCY_STOP ||
      stopReason == PumpStopReason::SAFETY_INTERLOCK ||
      stopReason == PumpStopReason::MAXIMUM_RUNTIME_REACHED) {
    currentSession_.faultEncountered = true;
  }
  if (stopReason == PumpStopReason::SENSOR_CONFIGURATION_CHANGED) {
    currentSession_.configChangedDuringSession = true;
  }

  // Volume delta if TankModel is configured and both start & end levels are
  // available
  const tank::TankModel &tm = sensorManager_.getTankModel();
  if (tm.isConfigured() && currentSession_.startLevelPct.hasValue() &&
      currentSession_.endLevelPct.hasValue()) {
    const OptionalFloat v0 =
        tm.volumeFromDepthPercent(currentSession_.startLevelPct.value);
    const OptionalFloat v1 =
        tm.volumeFromDepthPercent(currentSession_.endLevelPct.value);
    if (v0.hasValue() && v1.hasValue()) {
      currentSession_.estimatedVolumeDeltaLiters =
          OptionalFloat::some(v1.value - v0.value);
    }
  }

  // Learning eligibility for Phase 7: normal completion, no faults/config
  // changes, non-simulated, verified physical operation (remains false in Phase
  // 4 without feedback hardware).
  currentSession_.learningEligible =
      normalCompletion && !currentSession_.faultEncountered &&
      !currentSession_.configChangedDuringSession &&
      !currentSession_.simulatedSession &&
      currentSession_.physicalOperationVerified;

  sessionHistory_.push(currentSession_);
  sessionActive_ = false;
  emitEvent(PumpEventType::SESSION_COMPLETED, nowMs, stopReason,
            PumpCommandResultCode::ACCEPTED, currentSession_.sessionId);
}

void PumpController::emergencyStop(PumpCommandSource source,
                                   const char *reason) {
  (void)reason;
  const hal::TimeMs nowMs = clock_.millis();
  if (source != PumpCommandSource::SAFETY_MANAGER &&
      !safety_.isEmergencyStopped()) {
    safety_.triggerEmergencyStop(nowMs);
  }
  commandQueue_.cancelPendingStarts();
  commandRelayOff(PumpStopReason::EMERGENCY_STOP, nowMs, true);
}

bool PumpController::enterConfigurationPending(const char *reason) {
  (void)reason;
  const hal::TimeMs nowMs = clock_.millis();
  commandQueue_.cancelPendingStarts();

  if (state_ == PumpState::RUNNING || relay_.isEnergized()) {
    commandRelayOff(PumpStopReason::SENSOR_CONFIGURATION_CHANGED, nowMs, false);
  } else {
    relay_.forceOff();
  }

  if (state_ != PumpState::CONFIGURATION_PENDING) {
    preConfigState_ = (state_ == PumpState::FAULT_LOCKOUT)
                          ? PumpState::FAULT_LOCKOUT
                          : PumpState::IDLE;
    transitionTo(PumpState::CONFIGURATION_PENDING,
                 PumpTransitionReason::CONFIG_CHANGE_BEGIN, nowMs);
  }
  return !relay_.isEnergized();
}

bool PumpController::exitConfigurationPending(
    const PumpConfiguration &newPumpConfig, uint32_t newRevision,
    bool configValid) {
  const hal::TimeMs nowMs = clock_.millis();
  relay_.forceOff(); // Never auto-start immediately after sensor change.
  config_ = newPumpConfig;
  configRevision_ = newRevision;
  configValid_ = configValid;
  autoStartConfirmActive_ = false;
  autoStopConfirmActive_ = false;

  if (!configValid_) {
    lastStopReason_ = PumpStopReason::CONFIGURATION_INVALID;
    transitionTo(PumpState::FAULT_LOCKOUT,
                 PumpTransitionReason::CRITICAL_FAULT_TRIP, nowMs);
    emitEvent(PumpEventType::FAULT_LOCKOUT_ENTERED, nowMs,
              PumpStopReason::CONFIGURATION_INVALID);
    return false;
  }

  // Preserve prior critical lockout — changing sensors MUST NOT silently clear
  // unrelated faults!
  if (preConfigState_ == PumpState::FAULT_LOCKOUT ||
      safety_.isEmergencyStopped() || safety_.isLockoutActive()) {
    transitionTo(PumpState::FAULT_LOCKOUT,
                 PumpTransitionReason::CONFIG_CHANGE_END, nowMs);
    return true;
  }

  if (mode_ == PumpMode::OFF) {
    transitionTo(PumpState::STATE_DISABLED,
                 PumpTransitionReason::CONFIG_CHANGE_END, nowMs);
  } else {
    transitionTo(PumpState::IDLE, PumpTransitionReason::CONFIG_CHANGE_END,
                 nowMs);
  }
  return true;
}

bool PumpController::isDuplicateCommand(uint32_t commandId) const {
  if (commandId == 0U) {
    return false;
  }
  for (size_t i = 0U; i < 8U; ++i) {
    if (recentCmdIds_[i] == commandId) {
      return true;
    }
  }
  return false;
}

void PumpController::rememberCommandId(uint32_t commandId) {
  if (commandId == 0U) {
    return;
  }
  recentCmdIds_[recentCmdHead_] = commandId;
  recentCmdHead_ = (recentCmdHead_ + 1U) % 8U;
}

PumpCommandResult PumpController::submitCommand(const PumpCommand &cmd) {
  const hal::TimeMs nowMs = clock_.millis();
  emitEvent(PumpEventType::COMMAND_RECEIVED, nowMs);

  // Emergency stop executes immediately without waiting in queue.
  if (cmd.type == PumpCommandType::EMERGENCY_STOP) {
    emergencyStop(cmd.source, cmd.reason);
    emitEvent(PumpEventType::COMMAND_ACCEPTED, nowMs,
              PumpStopReason::EMERGENCY_STOP);
    return {cmd.commandId, PumpCommandResultCode::ACCEPTED, "emergency_stop"};
  }

  // Reject expired commands immediately (rollover-safe comparison).
  if (cmd.expiresAtMs != 0U &&
      static_cast<int32_t>(nowMs - cmd.expiresAtMs) > 0) {
    emitEvent(PumpEventType::COMMAND_REJECTED, nowMs, PumpStopReason::NONE,
              PumpCommandResultCode::EXPIRED_COMMAND);
    return {cmd.commandId, PumpCommandResultCode::EXPIRED_COMMAND,
            "command_expired"};
  }

  // Reject duplicate start requests.
  if (cmd.type == PumpCommandType::REQUEST_START &&
      isDuplicateCommand(cmd.commandId)) {
    emitEvent(PumpEventType::COMMAND_REJECTED, nowMs, PumpStopReason::NONE,
              PumpCommandResultCode::DUPLICATE_COMMAND);
    return {cmd.commandId, PumpCommandResultCode::DUPLICATE_COMMAND,
            "duplicate_start"};
  }

  // Reject stale configuration revision on mutating start commands if
  // explicitly provided.
  if (cmd.configRevision != 0U && cmd.configRevision != configRevision_) {
    emitEvent(PumpEventType::COMMAND_REJECTED, nowMs, PumpStopReason::NONE,
              PumpCommandResultCode::INVALID_CONFIGURATION);
    return {cmd.commandId, PumpCommandResultCode::INVALID_CONFIGURATION,
            "stale_revision"};
  }

  if (!commandQueue_.enqueue(cmd)) {
    emitEvent(PumpEventType::COMMAND_REJECTED, nowMs, PumpStopReason::NONE,
              PumpCommandResultCode::REJECTED);
    return {cmd.commandId, PumpCommandResultCode::REJECTED, "queue_full"};
  }

  // Process immediately when deterministic direct feedback is expected by
  // callers.
  PumpCommand next{};
  if (commandQueue_.popHighestPriority(next)) {
    return executeCommand(next, nowMs);
  }
  return {cmd.commandId, PumpCommandResultCode::ACCEPTED, "queued"};
}

safety::SafetyAuthorizationContext
PumpController::buildSafetyContext(bool isManual, hal::TimeMs nowMs) const {
  const uint32_t runSec =
      (state_ == PumpState::RUNNING) ? ((nowMs - runStartMs_) / 1000UL) : 0UL;
  const bool runtimeOver =
      (state_ == PumpState::RUNNING) && (runSec >= activeMaxRuntimeSec_);
  const bool dailyOver =
      (config_.dailyMaxRuntimeSec > 0UL) &&
      ((dailyRuntimeSec_ + runSec) >= config_.dailyMaxRuntimeSec);
  const bool cooldownAct =
      (state_ == PumpState::COOLDOWN) || (getCooldownRemainingSec() > 0UL);
  const bool rapidCycle = (config_.maxStartsPerHour > 0U) &&
                          (getStartsInLastHour() >= config_.maxStartsPerHour);
  const sensors::ConsistencyReport &cr = sensorManager_.getConsistencyReport();

  return {configValid_,
          installationVerified_,
          state_ == PumpState::CONFIGURATION_PENDING,
          state_ == PumpState::FAULT_LOCKOUT,
          cooldownAct || rapidCycle,
          runtimeOver || dailyOver,
          isManual,
          isPhysicalRelay_,
          &sensorManager_.getActiveMeasurement(),
          cr.status,
          cr.unresolvedDisagreement};
}

PumpCommandResultCode
PumpController::mapSafetyRejection(safety::SafetyRejectionReason r) const {
  switch (r) {
  case safety::SafetyRejectionReason::INSTALLATION_NOT_VERIFIED:
    return PumpCommandResultCode::INSTALLATION_NOT_VERIFIED;
  case safety::SafetyRejectionReason::CALIBRATION_REQUIRED:
    return PumpCommandResultCode::CALIBRATION_REQUIRED;
  case safety::SafetyRejectionReason::SENSOR_STALE:
    return PumpCommandResultCode::SENSOR_STALE;
  case safety::SafetyRejectionReason::SENSOR_UNAVAILABLE:
    return PumpCommandResultCode::SENSOR_UNAVAILABLE;
  case safety::SafetyRejectionReason::CONFIGURATION_IN_PROGRESS:
    return PumpCommandResultCode::CONFIGURATION_IN_PROGRESS;
  case safety::SafetyRejectionReason::RESTART_DELAY_ACTIVE:
    return PumpCommandResultCode::RESTART_DELAY_ACTIVE;
  case safety::SafetyRejectionReason::MAX_RUNTIME_EXCEEDED:
    return PumpCommandResultCode::RUNTIME_LIMIT_EXCEEDED;
  case safety::SafetyRejectionReason::INVALID_CONFIGURATION:
    return PumpCommandResultCode::INVALID_CONFIGURATION;
  case safety::SafetyRejectionReason::EMERGENCY_STOP_ACTIVE:
  case safety::SafetyRejectionReason::FAULT_LOCKOUT_ACTIVE:
  case safety::SafetyRejectionReason::PRODUCTION_RELAY_PROHIBITED:
  case safety::SafetyRejectionReason::SIMULATED_SOURCE_FORBIDDEN:
  case safety::SafetyRejectionReason::CRITICAL_SENSOR_DISAGREEMENT:
  case safety::SafetyRejectionReason::HARDWARE_INTERLOCK_UNVERIFIED:
  default:
    return PumpCommandResultCode::SAFETY_LOCKOUT;
  }
}

PumpCommandResult PumpController::executeCommand(const PumpCommand &cmd,
                                                 hal::TimeMs nowMs) {
  PumpCommandResult res{cmd.commandId, PumpCommandResultCode::REJECTED,
                        "unhandled"};
  switch (cmd.type) {
  case PumpCommandType::EMERGENCY_STOP:
    emergencyStop(cmd.source, cmd.reason);
    res = {cmd.commandId, PumpCommandResultCode::ACCEPTED, "emergency_stop"};
    break;
  case PumpCommandType::REQUEST_STOP:
    res = handleStopRequest(cmd, nowMs,
                            (cmd.source == PumpCommandSource::SAFETY_MANAGER)
                                ? PumpStopReason::SAFETY_INTERLOCK
                                : PumpStopReason::MANUAL_STOP);
    break;
  case PumpCommandType::SET_OPERATING_MODE:
    res = handleSetMode(cmd, nowMs);
    break;
  case PumpCommandType::RESET_FAULT:
    res = handleResetFault(cmd, nowMs);
    break;
  case PumpCommandType::REQUEST_START:
    res = handleStartRequest(cmd, nowMs);
    break;
  default:
    res = {cmd.commandId, PumpCommandResultCode::REJECTED, "unsupported_cmd"};
    break;
  }

  if (res.code == PumpCommandResultCode::ACCEPTED) {
    emitEvent(PumpEventType::COMMAND_ACCEPTED, nowMs, lastStopReason_,
              res.code);
  } else {
    emitEvent(PumpEventType::COMMAND_REJECTED, nowMs, lastStopReason_,
              res.code);
  }
  return res;
}

PumpCommandResult PumpController::handleSetMode(const PumpCommand &cmd,
                                                hal::TimeMs nowMs) {
  if (cmd.targetMode == PumpMode::PREDICTIVE) {
    return {cmd.commandId, PumpCommandResultCode::NOT_READY,
            "predictive_disabled_phase4"};
  }
  if (cmd.targetMode == PumpMode::SERVICE && !cmd.authorized) {
    return {cmd.commandId, PumpCommandResultCode::UNAUTHORIZED,
            "service_auth_required"};
  }

  const PumpMode prev = mode_;
  mode_ = cmd.targetMode;

  if (mode_ == PumpMode::OFF) {
    commandQueue_.cancelPendingStarts();
    if (state_ == PumpState::RUNNING || state_ == PumpState::START_PENDING ||
        relay_.isEnergized()) {
      commandRelayOff(PumpStopReason::MODE_CHANGED, nowMs, false);
    }
    if (state_ != PumpState::FAULT_LOCKOUT &&
        state_ != PumpState::CONFIGURATION_PENDING) {
      transitionTo(PumpState::STATE_DISABLED,
                   PumpTransitionReason::MODE_SET_OFF, nowMs);
    }
  } else {
    // Switching between AUTO/MANUAL/SERVICE stops an incompatible active run
    // safely.
    if (prev != mode_ &&
        (state_ == PumpState::RUNNING || state_ == PumpState::START_PENDING)) {
      commandRelayOff(PumpStopReason::MODE_CHANGED, nowMs, false);
    } else if (state_ == PumpState::STATE_DISABLED) {
      transitionTo(PumpState::IDLE, PumpTransitionReason::MODE_ENABLED, nowMs);
    }
  }

  if (prev != mode_) {
    emitEvent(PumpEventType::OPERATING_MODE_CHANGED, nowMs,
              PumpStopReason::NONE, PumpCommandResultCode::ACCEPTED,
              static_cast<uint32_t>(mode_));
  }
  return {cmd.commandId, PumpCommandResultCode::ACCEPTED, "mode_updated"};
}

PumpCommandResult PumpController::handleStopRequest(const PumpCommand &cmd,
                                                    hal::TimeMs nowMs,
                                                    PumpStopReason reason) {
  commandQueue_.cancelPendingStarts();
  if (state_ != PumpState::RUNNING && state_ != PumpState::START_PENDING &&
      !relay_.isEnergized()) {
    return {cmd.commandId, PumpCommandResultCode::ALREADY_STOPPED,
            "already_stopped"};
  }
  commandRelayOff(reason, nowMs, false);
  return {cmd.commandId, PumpCommandResultCode::ACCEPTED, "stopped"};
}

PumpCommandResult PumpController::handleResetFault(const PumpCommand &cmd,
                                                   hal::TimeMs nowMs) {
  if (state_ != PumpState::FAULT_LOCKOUT) {
    return {cmd.commandId, PumpCommandResultCode::ACCEPTED, "no_lockout"};
  }
  if (config_.faultResetPolicy == FaultResetPolicy::EXPLICIT_AUTHORIZED_ONLY &&
      !cmd.authorized) {
    return {cmd.commandId, PumpCommandResultCode::UNAUTHORIZED,
            "reset_auth_required"};
  }
  if (!configValid_) {
    return {cmd.commandId, PumpCommandResultCode::INVALID_CONFIGURATION,
            "config_invalid"};
  }
  if (safety_.isEmergencyStopped() || safety_.isLockoutActive()) {
    if (!safety_.requestFaultReset(cmd.authorized)) {
      return {cmd.commandId, PumpCommandResultCode::SAFETY_LOCKOUT,
              "safety_reset_denied"};
    }
  }

  // Fault reset NEVER directly activates the pump — returns to safe inactive
  // state.
  relay_.forceOff();
  lastSafetyRejection_ = safety::SafetyRejectionReason::NONE;
  if (mode_ == PumpMode::OFF) {
    transitionTo(PumpState::STATE_DISABLED,
                 PumpTransitionReason::FAULT_RESET_CLEARED, nowMs);
  } else {
    transitionTo(PumpState::IDLE, PumpTransitionReason::FAULT_RESET_CLEARED,
                 nowMs);
  }
  emitEvent(PumpEventType::FAULT_LOCKOUT_CLEARED, nowMs);
  return {cmd.commandId, PumpCommandResultCode::ACCEPTED, "fault_cleared"};
}

PumpCommandResult PumpController::handleStartRequest(const PumpCommand &cmd,
                                                     hal::TimeMs nowMs) {
  if (cmd.source == PumpCommandSource::PREDICTION_ENGINE ||
      mode_ == PumpMode::PREDICTIVE) {
    lastStartRejection_ = PumpCommandResultCode::NOT_READY;
    return {cmd.commandId, PumpCommandResultCode::NOT_READY,
            "predictive_not_ready"};
  }
  if (state_ == PumpState::RUNNING) {
    return {cmd.commandId, PumpCommandResultCode::ALREADY_RUNNING,
            "already_running"};
  }
  if (state_ == PumpState::CONFIGURATION_PENDING) {
    lastStartRejection_ = PumpCommandResultCode::CONFIGURATION_IN_PROGRESS;
    return {cmd.commandId, PumpCommandResultCode::CONFIGURATION_IN_PROGRESS,
            "cfg_in_progress"};
  }
  if (state_ == PumpState::FAULT_LOCKOUT) {
    lastStartRejection_ = PumpCommandResultCode::SAFETY_LOCKOUT;
    return {cmd.commandId, PumpCommandResultCode::SAFETY_LOCKOUT,
            "fault_lockout"};
  }
  if (mode_ == PumpMode::OFF || mode_ == PumpMode::SERVICE) {
    lastStartRejection_ = PumpCommandResultCode::INVALID_MODE;
    return {cmd.commandId, PumpCommandResultCode::INVALID_MODE,
            "mode_prohibits_start"};
  }

  const bool isManual = (cmd.source != PumpCommandSource::AUTOMATIC_CONTROLLER);
  if (isManual) {
    if (mode_ != PumpMode::MANUAL || !config_.manualControlEnabled) {
      lastStartRejection_ = PumpCommandResultCode::INVALID_MODE;
      return {cmd.commandId, PumpCommandResultCode::INVALID_MODE,
              "manual_mode_required"};
    }
    if (!cmd.authorized) {
      lastStartRejection_ = PumpCommandResultCode::UNAUTHORIZED;
      return {cmd.commandId, PumpCommandResultCode::UNAUTHORIZED,
              "manual_auth_required"};
    }
    if (cmd.requestedDurationSec == 0UL ||
        cmd.requestedDurationSec > config_.maxManualRuntimeSec) {
      lastStartRejection_ = PumpCommandResultCode::RUNTIME_LIMIT_EXCEEDED;
      return {cmd.commandId, PumpCommandResultCode::RUNTIME_LIMIT_EXCEEDED,
              "invalid_manual_duration"};
    }
    // Manual control must NEVER override high-level stop restrictions!
    if (hasSupplementaryHighStop()) {
      lastStartRejection_ = PumpCommandResultCode::REJECTED;
      return {cmd.commandId, PumpCommandResultCode::REJECTED,
              "high_level_reached"};
    }
    const sensors::SensorMeasurement &m = sensorManager_.getActiveMeasurement();
    if (m.measurementValid &&
        m.category != sensors::MeasurementCategory::BINARY_THRESHOLD &&
        m.maxPossibleLevelPct.hasValue() &&
        m.maxPossibleLevelPct.value >= config_.autoStopThresholdPct) {
      lastStartRejection_ = PumpCommandResultCode::REJECTED;
      return {cmd.commandId, PumpCommandResultCode::REJECTED,
              "tank_at_stop_threshold"};
    }
    if (m.measurementValid &&
        m.category == sensors::MeasurementCategory::BINARY_THRESHOLD) {
      PumpStopReason sr = PumpStopReason::NONE;
      if (evaluateAutomaticStrategy(sr) == AutoControlDecision::DEMAND_STOP) {
        lastStartRejection_ = PumpCommandResultCode::REJECTED;
        return {cmd.commandId, PumpCommandResultCode::REJECTED,
                "float_high_stop"};
      }
    }
  } else if (mode_ != PumpMode::AUTOMATIC) {
    lastStartRejection_ = PumpCommandResultCode::INVALID_MODE;
    return {cmd.commandId, PumpCommandResultCode::INVALID_MODE,
            "auto_mode_required"};
  }

  pruneStartWindow(nowMs);
  const safety::SafetyAuthorizationContext ctx =
      buildSafetyContext(isManual, nowMs);
  const safety::SafetyAuthorizationResult auth = safety_.authorizeStart(ctx);
  if (!auth.permitted) {
    lastSafetyRejection_ = auth.reason;
    lastStartRejection_ = mapSafetyRejection(auth.reason);
    return {cmd.commandId, lastStartRejection_,
            safety::safetyRejectionToStr(auth.reason)};
  }

  rememberCommandId(cmd.commandId);
  activeMaxRuntimeSec_ =
      isManual ? cmd.requestedDurationSec : config_.maxContinuousRuntimeSec;
  if (activeMaxRuntimeSec_ > config_.maxContinuousRuntimeSec) {
    activeMaxRuntimeSec_ = config_.maxContinuousRuntimeSec;
  }
  const uint32_t safetyMaxSec =
      safety_.getMaxPermittedRuntimeSec(activeMaxRuntimeSec_);
  if (safetyMaxSec < activeMaxRuntimeSec_) {
    activeMaxRuntimeSec_ = safetyMaxSec;
  }

  pendingStartSource_ = cmd.source;
  pendingManualDurationSec_ = cmd.requestedDurationSec;
  transitionTo(PumpState::START_PENDING,
               isManual ? PumpTransitionReason::MANUAL_START_REQUESTED
                        : PumpTransitionReason::AUTO_DEMAND_DETECTED,
               nowMs);

  if (!commandRelayOn(nowMs)) {
    lastSafetyRejection_ =
        safety::SafetyRejectionReason::PRODUCTION_RELAY_PROHIBITED;
    lastStartRejection_ = PumpCommandResultCode::SAFETY_LOCKOUT;
    transitionTo(PumpState::IDLE, PumpTransitionReason::START_ABORTED, nowMs);
    return {cmd.commandId, PumpCommandResultCode::SAFETY_LOCKOUT,
            "relay_locked_off"};
  }

  lastSafetyRejection_ = safety::SafetyRejectionReason::NONE;
  lastStartRejection_ = PumpCommandResultCode::ACCEPTED;
  transitionTo(PumpState::RUNNING, PumpTransitionReason::START_CONFIRMED,
               nowMs);
  beginSession(nowMs, cmd.source,
               isManual ? PumpTransitionReason::MANUAL_START_REQUESTED
                        : PumpTransitionReason::AUTO_DEMAND_DETECTED);
  return {cmd.commandId, PumpCommandResultCode::ACCEPTED, "running"};
}

bool PumpController::hasSupplementaryHighStop() const {
  // Check threshold slot (or secondary slot) for a valid high-level float
  // switch stop. A valid high-level stop MUST NEVER be ignored because another
  // sensor reads lower!
  const sensors::SensorSlot slots[2] = {sensors::SensorSlot::THRESHOLD,
                                        sensors::SensorSlot::SECONDARY};
  const sensors::FloatSwitchConfig &fcfg =
      sensorManager_.getConfig().floatConfig;

  for (size_t i = 0U; i < 2U; ++i) {
    const sensors::SensorMeasurement *m =
        sensorManager_.getSlotMeasurement(slots[i]);
    if (m != nullptr && m->measurementValid &&
        m->sensorType == sensors::SensorType::FLOAT_SWITCH &&
        m->thresholdReached.hasValue()) {
      const bool isHighRole =
          (fcfg.role == sensors::FloatSwitchRole::HIGH_LEVEL ||
           fcfg.controlMode == sensors::FloatControlMode::FIXED_HIGH_LEVEL ||
           fcfg.controlMode == sensors::FloatControlMode::SUPPLEMENTARY) &&
          fcfg.detectsAtOrAbove;
      if (isHighRole && m->thresholdReached.value) {
        return true;
      }
    }
  }
  return false;
}

PumpController::AutoControlDecision
PumpController::evaluateAutomaticStrategy(PumpStopReason &outStopReason) const {
  outStopReason = PumpStopReason::NONE;

  // 1. Supplementary high-level float stop always takes priority!
  if (hasSupplementaryHighStop()) {
    outStopReason = PumpStopReason::FLOAT_SWITCH_STOP;
    return AutoControlDecision::DEMAND_STOP;
  }

  // 2. Sensorless or invalid active measurement -> never treat unknown as
  // empty!
  const sensors::SensorMeasurement &m = sensorManager_.getActiveMeasurement();
  if (sensorManager_.isSensorless() || !m.measurementValid) {
    outStopReason = (m.health == sensors::SensorHealthState::STALE)
                        ? PumpStopReason::SENSOR_STALE
                        : PumpStopReason::SENSOR_FAILURE;
    return AutoControlDecision::SENSOR_UNSAFE_STOP;
  }

  // 3. Critical unresolved sensor disagreement -> safe stop
  const sensors::ConsistencyReport &cr = sensorManager_.getConsistencyReport();
  if (cr.status == sensors::ConsistencyStatus::DISCREPANCY_CONFIRMED &&
      cr.unresolvedDisagreement) {
    outStopReason = PumpStopReason::SENSOR_DISAGREEMENT;
    return AutoControlDecision::SENSOR_UNSAFE_STOP;
  }

  // 4. Sensor-specific strategies
  if (m.category == sensors::MeasurementCategory::BINARY_THRESHOLD &&
      m.sensorType == sensors::SensorType::FLOAT_SWITCH &&
      m.thresholdReached.hasValue()) {
    const sensors::FloatSwitchConfig &fcfg =
        sensorManager_.getConfig().floatConfig;
    const bool active = m.thresholdReached.value;

    switch (fcfg.controlMode) {
    case sensors::FloatControlMode::CABLE_HYSTERESIS: {
      // Mechanically separated upper & lower switching positions.
      const bool fillDemand = fcfg.activeMeansFillDemand ? active : !active;
      if (fillDemand) {
        return AutoControlDecision::DEMAND_START;
      }
      outStopReason = PumpStopReason::FLOAT_SWITCH_STOP;
      return AutoControlDecision::DEMAND_STOP;
    }
    case sensors::FloatControlMode::FIXED_HIGH_LEVEL: {
      // Fixed upper switch: stops when active; opposite state NEVER proves
      // low-level start!
      if (active) {
        outStopReason = PumpStopReason::FLOAT_SWITCH_STOP;
        return AutoControlDecision::DEMAND_STOP;
      }
      return AutoControlDecision::HOLD;
    }
    case sensors::FloatControlMode::FIXED_LOW_LEVEL: {
      // Fixed lower switch: contributes fill demand when active; opposite NEVER
      // proves full!
      if (active) {
        return AutoControlDecision::DEMAND_START;
      }
      return AutoControlDecision::HOLD;
    }
    case sensors::FloatControlMode::SUPPLEMENTARY:
    default: {
      if (fcfg.detectsAtOrAbove && active) {
        outStopReason = PumpStopReason::FLOAT_SWITCH_STOP;
        return AutoControlDecision::DEMAND_STOP;
      }
      return AutoControlDecision::HOLD;
    }
    }
  }

  if (m.category == sensors::MeasurementCategory::DISCRETE) {
    // Resistive reed ladder: use conservative interval bounds!
    // Start ONLY when upper bound confirms level <= start threshold.
    // Stop conservatively when upper bound indicates stop threshold may be
    // reached.
    if (!m.minPossibleLevelPct.hasValue() ||
        !m.maxPossibleLevelPct.hasValue()) {
      outStopReason = PumpStopReason::SENSOR_FAILURE;
      return AutoControlDecision::SENSOR_UNSAFE_STOP;
    }
    if (m.maxPossibleLevelPct.value >= config_.autoStopThresholdPct) {
      outStopReason = PumpStopReason::TARGET_LEVEL_REACHED;
      return AutoControlDecision::DEMAND_STOP;
    }
    if (m.isStable &&
        m.maxPossibleLevelPct.value <= config_.autoStartThresholdPct) {
      return AutoControlDecision::DEMAND_START;
    }
    return AutoControlDecision::HOLD;
  }

  if (m.category == sensors::MeasurementCategory::CONTINUOUS) {
    if (!m.waterLevelPct.hasValue()) {
      outStopReason = PumpStopReason::SENSOR_FAILURE;
      return AutoControlDecision::SENSOR_UNSAFE_STOP;
    }
    float levelValue = m.waterLevelPct.value;
    if (config_.thresholdBasis == ThresholdBasis::WATER_VOLUME_PERCENT &&
        m.waterDepthMeters.hasValue() &&
        sensorManager_.getTankModel().isConfigured()) {
      const OptionalFloat vPct =
          sensorManager_.getTankModel().computeVolumePercent(
              m.waterDepthMeters.value);
      if (vPct.hasValue()) {
        levelValue = vPct.value;
      }
    }

    if (levelValue >= config_.autoStopThresholdPct) {
      outStopReason = PumpStopReason::TARGET_LEVEL_REACHED;
      return AutoControlDecision::DEMAND_STOP;
    }
    if (levelValue <= config_.autoStartThresholdPct) {
      return AutoControlDecision::DEMAND_START;
    }
    return AutoControlDecision::HOLD;
  }

  outStopReason = PumpStopReason::SENSOR_FAILURE;
  return AutoControlDecision::SENSOR_UNSAFE_STOP;
}

void PumpController::tick() {
  const hal::TimeMs nowMs = clock_.millis();

  // Reset rolling 24-hour daily runtime window safely (rollover-safe
  // subtraction).
  if ((nowMs - dailyWindowStartMs_) >= kOneDayMs) {
    dailyWindowStartMs_ = nowMs;
    dailyRuntimeSec_ = 0U;
  }
  pruneStartWindow(nowMs);

  // Drain any queued commands in deterministic priority order.
  PumpCommand cmd{};
  while (commandQueue_.popHighestPriority(cmd)) {
    executeCommand(cmd, nowMs);
  }

  // Emergency stop / critical safety lockout always takes top priority.
  if ((safety_.isEmergencyStopped() || safety_.isLockoutActive()) &&
      state_ != PumpState::FAULT_LOCKOUT) {
    commandRelayOff(safety_.isEmergencyStopped()
                        ? PumpStopReason::EMERGENCY_STOP
                        : PumpStopReason::SAFETY_INTERLOCK,
                    nowMs, true);
    return;
  }

  if (state_ == PumpState::CONFIGURATION_PENDING ||
      state_ == PumpState::FAULT_LOCKOUT ||
      state_ == PumpState::STATE_DISABLED) {
    if (relay_.isEnergized()) {
      relay_.forceOff();
    }
    return;
  }

  // Cooldown completion check (rollover-safe)
  if (state_ == PumpState::COOLDOWN) {
    if (getCooldownRemainingSec() == 0UL) {
      emitEvent(PumpEventType::COOLDOWN_COMPLETED, nowMs);
      if (mode_ == PumpMode::OFF) {
        transitionTo(PumpState::STATE_DISABLED,
                     PumpTransitionReason::COOLDOWN_COMPLETE, nowMs);
      } else {
        transitionTo(PumpState::IDLE, PumpTransitionReason::COOLDOWN_COMPLETE,
                     nowMs);
      }
    }
    return;
  }

  // Running state supervision: enforce runtime limits, safety continuation, and
  // stop conditions.
  if (state_ == PumpState::RUNNING) {
    const bool isManual = (mode_ == PumpMode::MANUAL);
    const uint32_t runSec = (nowMs - runStartMs_) / 1000UL;

    // 1. Hard runtime limit enforcement (NEVER delayed by confirmation timers)
    if (runSec >= activeMaxRuntimeSec_ ||
        (config_.dailyMaxRuntimeSec > 0UL &&
         (dailyRuntimeSec_ + runSec) >= config_.dailyMaxRuntimeSec)) {
      emitEvent(PumpEventType::RUNTIME_LIMIT_REACHED, nowMs,
                PumpStopReason::MAXIMUM_RUNTIME_REACHED,
                PumpCommandResultCode::ACCEPTED, runSec);
      commandRelayOff(PumpStopReason::MAXIMUM_RUNTIME_REACHED, nowMs, false);
      return;
    }

    // 2. Continuous safety authorization check
    const safety::SafetyAuthorizationContext ctx =
        buildSafetyContext(isManual, nowMs);
    const safety::SafetyAuthorizationResult auth =
        safety_.authorizeContinueRunning(ctx);
    if (!auth.permitted) {
      lastSafetyRejection_ = auth.reason;
      PumpStopReason sr = PumpStopReason::SAFETY_INTERLOCK;
      bool lockout = false;
      if (auth.reason == safety::SafetyRejectionReason::EMERGENCY_STOP_ACTIVE) {
        sr = PumpStopReason::EMERGENCY_STOP;
        lockout = true;
      } else if (auth.reason == safety::SafetyRejectionReason::SENSOR_STALE) {
        sr = PumpStopReason::SENSOR_STALE;
      } else if (auth.reason ==
                     safety::SafetyRejectionReason::SENSOR_UNAVAILABLE ||
                 auth.reason ==
                     safety::SafetyRejectionReason::CALIBRATION_REQUIRED) {
        sr = PumpStopReason::SENSOR_FAILURE;
      } else if (auth.reason ==
                 safety::SafetyRejectionReason::CRITICAL_SENSOR_DISAGREEMENT) {
        sr = PumpStopReason::SENSOR_DISAGREEMENT;
        lockout = true;
      }
      commandRelayOff(sr, nowMs, lockout);
      return;
    }

    // 3. Immediate supplementary high-level stop (applies to BOTH AUTO and
    // MANUAL!)
    if (hasSupplementaryHighStop()) {
      commandRelayOff(PumpStopReason::FLOAT_SWITCH_STOP, nowMs, false);
      return;
    }

    // 4. Sensor-based stop evaluation
    PumpStopReason stopReason = PumpStopReason::NONE;
    const AutoControlDecision decision = evaluateAutomaticStrategy(stopReason);
    if (decision == AutoControlDecision::SENSOR_UNSAFE_STOP &&
        config_.stopOnSensorFault) {
      commandRelayOff(stopReason, nowMs, false);
      return;
    }

    if (decision == AutoControlDecision::DEMAND_STOP) {
      // Normal target stop honors short stopConfirmMs; critical float stops
      // immediately.
      if (stopReason == PumpStopReason::FLOAT_SWITCH_STOP ||
          config_.stopConfirmMs == 0UL) {
        commandRelayOff(stopReason, nowMs, false);
        return;
      }
      if (!autoStopConfirmActive_) {
        autoStopConfirmActive_ = true;
        autoStopConfirmSinceMs_ = nowMs;
      } else if ((nowMs - autoStopConfirmSinceMs_) >= config_.stopConfirmMs) {
        commandRelayOff(stopReason, nowMs, false);
        return;
      }
    } else {
      autoStopConfirmActive_ = false;
    }
    return;
  }

  // IDLE state: evaluate automatic start demand only in AUTOMATIC mode
  if (state_ == PumpState::IDLE && mode_ == PumpMode::AUTOMATIC) {
    PumpStopReason stopReason = PumpStopReason::NONE;
    const AutoControlDecision decision = evaluateAutomaticStrategy(stopReason);
    if (decision == AutoControlDecision::DEMAND_START) {
      if (!autoStartConfirmActive_) {
        autoStartConfirmActive_ = true;
        autoStartConfirmSinceMs_ = nowMs;
      }
      if ((nowMs - autoStartConfirmSinceMs_) >= config_.startConfirmMs) {
        autoStartConfirmActive_ = false;
        const PumpCommand autoCmd =
            PumpCommand::makeStart(0U, PumpCommandSource::AUTOMATIC_CONTROLLER,
                                   nowMs, 0UL, true, "auto_demand");
        handleStartRequest(autoCmd, nowMs);
      }
    } else {
      autoStartConfirmActive_ = false;
    }
  }
}

void PumpController::recordStartTimestamp(hal::TimeMs nowMs) {
  pruneStartWindow(nowMs);
  if (startWindowCount_ < app_config::PUMP_START_WINDOW_CAPACITY) {
    startWindowMs_[startWindowCount_++] = nowMs;
  } else {
    for (size_t i = 1U; i < app_config::PUMP_START_WINDOW_CAPACITY; ++i) {
      startWindowMs_[i - 1U] = startWindowMs_[i];
    }
    startWindowMs_[app_config::PUMP_START_WINDOW_CAPACITY - 1U] = nowMs;
  }
}

void PumpController::pruneStartWindow(hal::TimeMs nowMs) {
  size_t keep = 0U;
  for (size_t i = 0U; i < startWindowCount_; ++i) {
    if ((nowMs - startWindowMs_[i]) < kOneHourMs) {
      startWindowMs_[keep++] = startWindowMs_[i];
    }
  }
  startWindowCount_ = keep;
}

uint32_t PumpController::getCurrentRuntimeSec() const {
  if (state_ != PumpState::RUNNING) {
    return 0UL;
  }
  return (clock_.millis() - runStartMs_) / 1000UL;
}

uint32_t PumpController::getRemainingPermittedRuntimeSec() const {
  if (state_ != PumpState::RUNNING) {
    return config_.maxContinuousRuntimeSec;
  }
  const uint32_t elapsed = getCurrentRuntimeSec();
  return (elapsed >= activeMaxRuntimeSec_) ? 0UL
                                           : (activeMaxRuntimeSec_ - elapsed);
}

uint32_t PumpController::getCooldownRemainingSec() const {
  if (!hasStoppedBefore_) {
    return 0UL;
  }
  const uint32_t elapsedSec = (clock_.millis() - lastStopMs_) / 1000UL;
  return (elapsedSec >= config_.minRestartIntervalSec)
             ? 0UL
             : (config_.minRestartIntervalSec - elapsedSec);
}

uint8_t PumpController::getStartsInLastHour() const {
  const hal::TimeMs nowMs = clock_.millis();
  uint8_t count = 0U;
  for (size_t i = 0U; i < startWindowCount_; ++i) {
    if ((nowMs - startWindowMs_[i]) < kOneHourMs) {
      ++count;
    }
  }
  return count;
}

PumpTelemetrySnapshot PumpController::getTelemetrySnapshot() const {
  const sensors::SensorSystemConfiguration &sc = sensorManager_.getConfig();
  const sensors::SensorMeasurement &m = sensorManager_.getActiveMeasurement();
  PumpTelemetrySnapshot snap{};
  snap.configuredPrimarySensor = sc.primaryType;
  snap.configuredSecondarySensor = sc.secondaryType;
  snap.activeMeasurementSource = m.sensorType;
  snap.sensorHealth = m.health;
  snap.calibrationStatus = m.calibrationStatus;
  snap.installationVerified = installationVerified_;
  snap.configRevision = configRevision_;
  snap.operatingMode = mode_;
  snap.pumpState = state_;
  snap.commandedRelayOn = relay_.isEnergized();
  snap.physicalFeedbackAvailable = false;
  snap.physicalPumpVerifiedRunning = false;
  snap.currentRuntimeSec = getCurrentRuntimeSec();
  snap.previousRuntimeSec = previousRuntimeSec_;
  snap.remainingPermittedRuntimeSec = getRemainingPermittedRuntimeSec();
  snap.cooldownRemainingSec = getCooldownRemainingSec();
  snap.totalCommandedRuntimeSec =
      totalCommandedRuntimeSec_ + snap.currentRuntimeSec;
  snap.totalStartCount = totalStartCount_;
  snap.startsInLastHour = getStartsInLastHour();
  snap.lastStopReason = lastStopReason_;
  snap.activeSensorFault = m.faultCode;
  snap.lastSafetyRejection = lastSafetyRejection_;
  snap.lastStartRejection = lastStartRejection_;
  snap.faultLockoutActive = (state_ == PumpState::FAULT_LOCKOUT);
  snap.predictiveReady = (predictionAdvisor_ != nullptr) &&
                         predictionAdvisor_->isReady() &&
                         config_.predictiveModeEnabled;
  return snap;
}

} // namespace pump
} // namespace tankview
