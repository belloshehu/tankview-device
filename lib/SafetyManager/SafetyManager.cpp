#include "SafetyManager.h"

#include <math.h>
#include <string.h>

namespace tankview {
namespace safety {

namespace {
constexpr uint32_t kOneMinuteMs = 60000UL;
}  // namespace

SafetyManager::SafetyManager(const hal::IClock& clock, const sensors::SensorManager& sensorManager,
                             syshealth::SystemHealthMonitor* systemHealth,
                             const diagnostics::IDryRunEvidenceProvider* dryRunProvider,
                             const diagnostics::IPumpFeedbackProvider* feedbackProvider,
                             const hal::HardwareCapabilityRegistry* capabilityRegistry,
                             bool isSimulationInstance)
    : clock_(clock),
      sensorManager_(sensorManager),
      systemHealth_(systemHealth),
      dryRunProvider_(dryRunProvider),
      feedbackProvider_(feedbackProvider),
      capabilityRegistry_(capabilityRegistry),
      isSimulationInstance_(isSimulationInstance),
      policy_(isSimulationInstance ? SafetyPolicyConfig::createSimulationDefault()
                                   : SafetyPolicyConfig::createProductionDefault()),
      faultManager_(),
      fillingEvaluator_(),
      shutdownFn_(nullptr),
      shutdownCtx_(nullptr),
      initialized_(false),
      installationVerified_(false),
      emergencyStopped_(false),
      inShutdownCallback_(false),
      recoveryPending_(false),
      maintenanceInhibited_(false),
      lastConfigValid_(true),
      overflowHighActive_(false),
      secondaryFallbackActive_(false),
      lastConfiguredMaxRuntimeSec_(app_config::PUMP_DEFAULT_MAX_RUNTIME_SEC),
      lastConfigRevision_(1U),
      restartRestrictionStartMs_(0U),
      restartRestrictionSec_(0U),
      restartRestrictionActive_(false),
      hasLastFloatState_(false),
      lastFloatState_(false),
      floatTransitionCount_(0U),
      hasLastPressureLevel_(false),
      lastPressureLevelPct_(0.0f),
      state_(SafetyState::INITIALIZING),
      lastDecision_{},
      lastShutdownLatencyUs_(0U),
      lastFaultCtx_{} {
    memset(floatTransitionsMs_, 0, sizeof(floatTransitionsMs_));
}

bool SafetyManager::init(const SafetyPolicyConfig& policy) {
    if (!policy.validate()) {
        return false;
    }
    policy_ = policy;
    // Enforce Phase 5 non-negotiable production guards even if caller attempted mutation.
    policy_.productionPhysicalRelayAllowed = false;
    policy_.predictiveActivationAllowed    = false;
    if (!isSimulationInstance_) {
        policy_.allowSimulatedOperation = false;
    }

    faultManager_.resetAll();
    faultManager_.setAutoRetryConfig(policy_.autoRetry);
    fillingEvaluator_.configure(policy_.filling);
    fillingEvaluator_.reset();

    emergencyStopped_         = false;
    recoveryPending_          = false;
    overflowHighActive_       = false;
    secondaryFallbackActive_  = false;
    hasLastFloatState_        = false;
    floatTransitionCount_     = 0U;
    hasLastPressureLevel_     = false;
    lastShutdownLatencyUs_    = 0U;
    restartRestrictionActive_ = false;
    restartRestrictionSec_    = 0U;

    const hal::TimeMs nowMs = clock_.millis();
    lastFaultCtx_           = fault::FaultContextSnapshot{};
    lastFaultCtx_.simulated = isSimulationInstance_;

    // Inspect boot reset reason from SystemHealthMonitor (Section 21)
    if (systemHealth_ != nullptr) {
        const syshealth::SystemHealthSnapshot sh = systemHealth_->getSnapshot();
        if (sh.watchdogOrPanicReset) {
            faultManager_.raiseFault(fault::FaultCode::WATCHDOG_RESET,
                                     fault::FaultSeverity::CRITICAL,
                                     fault::FaultConfidence::CONFIRMED,
                                     fault::FaultSource::SYSTEM_HEALTH, nowMs, lastFaultCtx_,
                                     static_cast<float>(sh.resetReason), 0.0f,
                                     syshealth::resetReasonToStr(sh.resetReason));
            faultManager_.logSafetyEvent(fault::SafetyEventType::UNEXPECTED_RESET_DETECTED,
                                         fault::FaultCode::WATCHDOG_RESET,
                                         fault::FaultSeverity::CRITICAL,
                                         fault::FaultConfidence::CONFIRMED, nowMs, lastFaultCtx_,
                                         syshealth::resetReasonToStr(sh.resetReason), true);
            restartRestrictionActive_  = true;
            restartRestrictionStartMs_ = nowMs;
            restartRestrictionSec_     = policy_.unexpectedResetCooldownSec;
        } else if (sh.unexpectedResetDetected) {
            faultManager_.raiseFault(fault::FaultCode::UNEXPECTED_RESET,
                                     fault::FaultSeverity::WARNING,
                                     fault::FaultConfidence::CONFIRMED,
                                     fault::FaultSource::SYSTEM_HEALTH, nowMs, lastFaultCtx_,
                                     static_cast<float>(sh.resetReason), 0.0f,
                                     syshealth::resetReasonToStr(sh.resetReason));
            faultManager_.logSafetyEvent(fault::SafetyEventType::UNEXPECTED_RESET_DETECTED,
                                         fault::FaultCode::UNEXPECTED_RESET,
                                         fault::FaultSeverity::WARNING,
                                         fault::FaultConfidence::CONFIRMED, nowMs, lastFaultCtx_,
                                         syshealth::resetReasonToStr(sh.resetReason), true);
            restartRestrictionActive_  = true;
            restartRestrictionStartMs_ = nowMs;
            restartRestrictionSec_     = policy_.unexpectedResetCooldownSec;
        }
    }

    // Explicitly record dry-run hardware unavailability if absent (never fake dry-run detection)
    if (dryRunProvider_ == nullptr || !dryRunProvider_->isHardwareAvailable()) {
        faultManager_.raiseFault(fault::FaultCode::DRY_RUN_PROTECTION_UNAVAILABLE,
                                 fault::FaultSeverity::INFO, fault::FaultConfidence::CONFIRMED,
                                 fault::FaultSource::DRY_RUN_INTERFACE, nowMs, lastFaultCtx_);
    }

    initialized_ = true;
    state_       = faultManager_.hasActiveLockoutFault() ? SafetyState::LOCKOUT
                                                         : (restartRestrictionActive_
                                                                ? SafetyState::RESTRICTED
                                                                : SafetyState::NORMAL);
    return true;
}

void SafetyManager::setImmediateShutdownHandler(ImmediateShutdownFn fn, void* userCtx) {
    shutdownFn_  = fn;
    shutdownCtx_ = userCtx;
}

fault::FaultContextSnapshot SafetyManager::buildFaultCtx(const SafetyEvaluationInput& in) const {
    const sensors::SensorMeasurement& m = sensorManager_.getActiveMeasurement();
    fault::FaultContextSnapshot ctx{};
    ctx.configRevision   = in.pumpTelemetry.configRevision;
    ctx.sessionId        = in.activeSessionId;
    ctx.simulated        = isSimulationInstance_ ||
                           (m.source == sensors::MeasurementSource::SIMULATED);
    ctx.activeSensorType = m.sensorType;
    ctx.sensorHealth     = m.health;
    ctx.sensorLevelValid = m.measurementValid && m.waterLevelPct.hasValue();
    ctx.sensorLevelPct   = m.waterLevelPct.hasValue() ? m.waterLevelPct.value : 0.0f;
    ctx.pumpState        = in.pumpTelemetry.pumpState;
    ctx.pumpRuntimeSec   = in.pumpTelemetry.currentRuntimeSec;
    return ctx;
}

void SafetyManager::invokeImmediateShutdown(hal::TimeMs nowMs,
                                            const fault::FaultContextSnapshot& fctx,
                                            const char* reason) {
    if (inShutdownCallback_) {
        return;
    }
    inShutdownCallback_  = true;
    const hal::TimeUs t0 = clock_.micros();
    if (shutdownFn_ != nullptr) {
        shutdownFn_(shutdownCtx_, reason);
    }
    const hal::TimeUs t1   = clock_.micros();
    lastShutdownLatencyUs_ = t1 - t0;
    inShutdownCallback_    = false;

    faultManager_.logSafetyEvent(fault::SafetyEventType::PUMP_SHUTDOWN_COMMANDED,
                                 fault::FaultCode::EMERGENCY_STOP_ACTIVE,
                                 fault::FaultSeverity::CRITICAL,
                                 fault::FaultConfidence::CONFIRMED, nowMs, fctx, reason, true);
}

void SafetyManager::evaluateSystemHealth(const SafetyEvaluationInput& in, hal::TimeMs nowMs,
                                         const fault::FaultContextSnapshot& fctx) {
    (void)in;
    if (systemHealth_ == nullptr) {
        return;
    }
    const syshealth::SystemHealthSnapshot sh = systemHealth_->getSnapshot();

    if (sh.loopDeadlineFault) {
        faultManager_.raiseFault(fault::FaultCode::LOOP_DEADLINE_EXCEEDED,
                                 fault::FaultSeverity::CRITICAL,
                                 fault::FaultConfidence::CONFIRMED,
                                 fault::FaultSource::SYSTEM_HEALTH, nowMs, fctx,
                                 static_cast<float>(sh.lastLoopDurationUs),
                                 static_cast<float>(sh.missedDeadlineCount), "loop_deadline");
    } else {
        faultManager_.markConditionCleared(fault::FaultCode::LOOP_DEADLINE_EXCEEDED, nowMs, fctx);
    }

    if (sh.heapCritical) {
        faultManager_.raiseFault(fault::FaultCode::LOW_HEAP_CRITICAL,
                                 fault::FaultSeverity::CRITICAL,
                                 fault::FaultConfidence::CONFIRMED,
                                 fault::FaultSource::SYSTEM_HEALTH, nowMs, fctx,
                                 static_cast<float>(sh.freeHeapBytes), 0.0f, "heap_crit");
    } else {
        faultManager_.markConditionCleared(fault::FaultCode::LOW_HEAP_CRITICAL, nowMs, fctx);
    }

    if (sh.heapWarning && !sh.heapCritical) {
        faultManager_.raiseFault(fault::FaultCode::LOW_HEAP_WARNING, fault::FaultSeverity::WARNING,
                                 fault::FaultConfidence::CONFIRMED,
                                 fault::FaultSource::SYSTEM_HEALTH, nowMs, fctx,
                                 static_cast<float>(sh.freeHeapBytes), 0.0f, "heap_warn");
    } else if (!sh.heapWarning) {
        faultManager_.markConditionCleared(fault::FaultCode::LOW_HEAP_WARNING, nowMs, fctx);
    }

    if (sh.eventQueueOverflows > 0U || faultManager_.getEventLog().overflowCount() > 0U) {
        faultManager_.raiseFault(fault::FaultCode::EVENT_QUEUE_OVERFLOW,
                                 fault::FaultSeverity::WARNING, fault::FaultConfidence::CONFIRMED,
                                 fault::FaultSource::SYSTEM_HEALTH, nowMs, fctx);
    }

    // Boot reset conditions become recovery-eligible immediately after boot (trigger is past),
    // while still requiring acknowledgement/reset if latched.
    if (faultManager_.hasActiveFault(fault::FaultCode::WATCHDOG_RESET)) {
        faultManager_.markConditionCleared(fault::FaultCode::WATCHDOG_RESET, nowMs, fctx);
    }
    if (faultManager_.hasActiveFault(fault::FaultCode::UNEXPECTED_RESET)) {
        faultManager_.markConditionCleared(fault::FaultCode::UNEXPECTED_RESET, nowMs, fctx);
    }
}

void SafetyManager::evaluateConfigAndStorage(const SafetyEvaluationInput& in, hal::TimeMs nowMs,
                                             const fault::FaultContextSnapshot& fctx) {
    lastConfigValid_             = in.configValid;
    lastConfiguredMaxRuntimeSec_ = in.configuredMaxRuntimeSec;
    lastConfigRevision_          = in.pumpTelemetry.configRevision;

    if (!in.configValid) {
        faultManager_.raiseFault(fault::FaultCode::CONFIG_INVALID, fault::FaultSeverity::CRITICAL,
                                 fault::FaultConfidence::CONFIRMED,
                                 fault::FaultSource::CONFIG_SERVICE, nowMs, fctx);
    } else {
        faultManager_.markConditionCleared(fault::FaultCode::CONFIG_INVALID, nowMs, fctx);
    }

    if (in.configCorrupted) {
        faultManager_.raiseFault(fault::FaultCode::CONFIG_CORRUPTED,
                                 fault::FaultSeverity::CRITICAL,
                                 fault::FaultConfidence::CONFIRMED, fault::FaultSource::STORAGE,
                                 nowMs, fctx);
    } else {
        faultManager_.markConditionCleared(fault::FaultCode::CONFIG_CORRUPTED, nowMs, fctx);
    }

    if (in.storageError) {
        faultManager_.raiseFault(fault::FaultCode::STORAGE_FAILURE, fault::FaultSeverity::ERROR,
                                 fault::FaultConfidence::CONFIRMED, fault::FaultSource::STORAGE,
                                 nowMs, fctx);
    } else {
        faultManager_.markConditionCleared(fault::FaultCode::STORAGE_FAILURE, nowMs, fctx);
    }

    if (!installationVerified_) {
        faultManager_.raiseFault(fault::FaultCode::INSTALLATION_UNVERIFIED,
                                 fault::FaultSeverity::WARNING, fault::FaultConfidence::CONFIRMED,
                                 fault::FaultSource::CONFIG_SERVICE, nowMs, fctx);
    } else {
        faultManager_.markConditionCleared(fault::FaultCode::INSTALLATION_UNVERIFIED, nowMs, fctx);
    }

    if (!isSimulationInstance_ && !policy_.productionPhysicalRelayAllowed) {
        faultManager_.raiseFault(fault::FaultCode::SAFETY_PRODUCTION_PROHIBITED,
                                 fault::FaultSeverity::WARNING, fault::FaultConfidence::CONFIRMED,
                                 fault::FaultSource::SAFETY_MANAGER, nowMs, fctx);
    }
}

void SafetyManager::evaluateSensorsAndOverflow(const SafetyEvaluationInput& in, hal::TimeMs nowMs,
                                               const fault::FaultContextSnapshot& fctx,
                                               bool& outHighOverflowActive,
                                               bool& outSecondaryFallback) {
    outHighOverflowActive = false;
    outSecondaryFallback  = false;

    const sensors::SensorSystemConfiguration& sc = sensorManager_.getConfig();
    const sensors::SensorMeasurement& active     = sensorManager_.getActiveMeasurement();
    const sensors::ConsistencyReport& cr         = sensorManager_.getConsistencyReport();
    const sensors::SensorSlot activeSlot         = sensorManager_.getActiveSourceSlot();

    // Detect secondary failover (DEGRADED operation)
    if (sc.primaryType != sensors::SensorType::NONE &&
        activeSlot == sensors::SensorSlot::SECONDARY && active.measurementValid) {
        outSecondaryFallback = true;
    }

    // 1. All sensors unavailable / Sensorless state
    if (sensorManager_.isSensorless()) {
        faultManager_.raiseFault(fault::FaultCode::ALL_SENSORS_UNAVAILABLE,
                                 fault::FaultSeverity::ERROR, fault::FaultConfidence::CONFIRMED,
                                 fault::FaultSource::SENSOR_MANAGER, nowMs, fctx);
    } else {
        faultManager_.markConditionCleared(fault::FaultCode::ALL_SENSORS_UNAVAILABLE, nowMs, fctx);
    }

    // 2. Multi-sensor disagreement
    if (cr.status == sensors::ConsistencyStatus::DISCREPANCY_CONFIRMED &&
        cr.unresolvedDisagreement) {
        faultManager_.raiseFault(fault::FaultCode::SENSOR_DISAGREEMENT,
                                 fault::FaultSeverity::CRITICAL,
                                 fault::FaultConfidence::CONFIRMED,
                                 fault::FaultSource::SENSOR_MANAGER, nowMs, fctx,
                                 cr.maxObservedDeltaPct, 0.0f, "unresolved_disagreement");
    } else if (cr.status == sensors::ConsistencyStatus::DISCREPANCY_CONFIRMED) {
        // Culprit isolated (e.g., 3-sensor majority vote) -> DEGRADED warning
        faultManager_.raiseFault(fault::FaultCode::SENSOR_DISAGREEMENT,
                                 fault::FaultSeverity::WARNING, fault::FaultConfidence::PROBABLE,
                                 fault::FaultSource::SENSOR_MANAGER, nowMs, fctx,
                                 cr.maxObservedDeltaPct, 0.0f, "culprit_isolated");
        outSecondaryFallback = true;
    } else {
        faultManager_.markConditionCleared(fault::FaultCode::SENSOR_DISAGREEMENT, nowMs, fctx);
    }

    // 3. Conservative Overflow-Risk Check across ALL slots (Section 13)
    // NEVER ignore a valid high-level float indication because another sensor reads lower!
    const sensors::SensorSlot allSlots[3] = {sensors::SensorSlot::PRIMARY,
                                             sensors::SensorSlot::SECONDARY,
                                             sensors::SensorSlot::THRESHOLD};
    for (size_t s = 0U; s < 3U; ++s) {
        const sensors::SensorMeasurement* sm = sensorManager_.getSlotMeasurement(allSlots[s]);
        if (sm == nullptr || !sm->measurementValid ||
            sm->health == sensors::SensorHealthState::STALE ||
            sm->health == sensors::SensorHealthState::FAULTY) {
            continue;
        }
        if (sm->sensorType == sensors::SensorType::FLOAT_SWITCH &&
            sm->thresholdReached.hasValue() && sm->thresholdReached.value) {
            const bool isHighStopFloat =
                sc.floatConfig.detectsAtOrAbove &&
                (sc.floatConfig.controlMode == sensors::FloatControlMode::FIXED_HIGH_LEVEL ||
                 sc.floatConfig.controlMode == sensors::FloatControlMode::SUPPLEMENTARY ||
                 sc.floatConfig.role == sensors::FloatSwitchRole::HIGH_LEVEL);
            if (isHighStopFloat) {
                outHighOverflowActive = true;
            }
        }
    }

    if (outHighOverflowActive && in.pumpTelemetry.pumpState == pump::PumpState::RUNNING) {
        faultManager_.raiseFault(fault::FaultCode::OVERFLOW_RISK_HIGH_LEVEL,
                                 fault::FaultSeverity::CRITICAL,
                                 fault::FaultConfidence::CONFIRMED,
                                 fault::FaultSource::FLOAT_SENSOR, nowMs, fctx, 100.0f, 0.0f,
                                 "high_float_stop");
    } else if (!outHighOverflowActive) {
        faultManager_.markConditionCleared(fault::FaultCode::OVERFLOW_RISK_HIGH_LEVEL, nowMs, fctx);
    }

    // 4. Per-slot detailed sensor fault mapping (Float, Reed, HX710B Pressure)
    bool commFail       = false;
    bool satFail        = false;
    bool calFail        = false;
    bool staleFail      = false;
    bool reedResFail    = false;
    bool reedStepFail   = false;
    bool presRangeFail  = false;
    bool presLeakWarn   = false;
    bool presDriftWarn  = false;
    bool floatChatter   = false;
    bool noiseWarn      = false;
    bool unavailFail    = false;

    for (size_t s = 0U; s < 3U; ++s) {
        const sensors::SensorMeasurement* sm = sensorManager_.getSlotMeasurement(allSlots[s]);
        if (sm == nullptr || sm->sensorType == sensors::SensorType::NONE) {
            continue;
        }
        // Only evaluate active/configured slot fault details
        if (sm->health == sensors::SensorHealthState::UNCONFIGURED) {
            continue;
        }

        switch (sm->faultCode) {
            case sensors::SensorFaultCode::COMM_FAILURE:
            case sensors::SensorFaultCode::DATA_READY_TIMEOUT:
                commFail = true;
                break;
            case sensors::SensorFaultCode::ADC_SATURATED_HIGH:
            case sensors::SensorFaultCode::ADC_SATURATED_LOW:
                satFail = true;
                break;
            case sensors::SensorFaultCode::CALIBRATION_MISSING:
            case sensors::SensorFaultCode::CALIBRATION_INVALID:
                calFail = true;
                break;
            case sensors::SensorFaultCode::STALE_MEASUREMENT:
                staleFail = true;
                break;
            case sensors::SensorFaultCode::OPEN_CIRCUIT:
            case sensors::SensorFaultCode::SHORT_CIRCUIT:
            case sensors::SensorFaultCode::INVALID_RESISTANCE:
                if (sm->sensorType == sensors::SensorType::RESISTIVE_REED) {
                    reedResFail = true;
                } else {
                    unavailFail = true;
                }
                break;
            case sensors::SensorFaultCode::UNRECOGNIZED_STEP:
                reedStepFail = true;
                break;
            case sensors::SensorFaultCode::OUT_OF_RANGE:
                if (sm->sensorType == sensors::SensorType::PRESSURE_HX710) {
                    presRangeFail = true;
                } else if (sm->sensorType == sensors::SensorType::RESISTIVE_REED) {
                    reedResFail = true;
                }
                break;
            case sensors::SensorFaultCode::EXCESSIVE_SWITCHING:
            case sensors::SensorFaultCode::UNSTABLE_INPUT:
                floatChatter = true;
                break;
            case sensors::SensorFaultCode::EXCESSIVE_NOISE:
                noiseWarn = true;
                break;
            case sensors::SensorFaultCode::SUSPECTED_PNEUMATIC_LEAK:
                presLeakWarn = true;
                break;
            case sensors::SensorFaultCode::SUSPECTED_DRIFT:
                presDriftWarn = true;
                break;
            case sensors::SensorFaultCode::NOT_INITIALIZED:
            case sensors::SensorFaultCode::INVALID_CONFIGURATION:
                unavailFail = true;
                break;
            case sensors::SensorFaultCode::NONE:
            default:
                break;
        }

        // Float switching frequency supervision (Section 9)
        if (sm->sensorType == sensors::SensorType::FLOAT_SWITCH && sm->measurementValid &&
            sm->thresholdReached.hasValue()) {
            const bool cur = sm->thresholdReached.value;
            if (hasLastFloatState_ && cur != lastFloatState_) {
                if (floatTransitionCount_ < 16U) {
                    floatTransitionsMs_[floatTransitionCount_++] = nowMs;
                } else {
                    for (size_t k = 1U; k < 16U; ++k) {
                        floatTransitionsMs_[k - 1U] = floatTransitionsMs_[k];
                    }
                    floatTransitionsMs_[15U] = nowMs;
                }
            }
            lastFloatState_    = cur;
            hasLastFloatState_ = true;

            // Prune transitions older than 60 s (rollover-safe)
            size_t keep = 0U;
            for (size_t k = 0U; k < floatTransitionCount_; ++k) {
                if ((nowMs - floatTransitionsMs_[k]) < kOneMinuteMs) {
                    floatTransitionsMs_[keep++] = floatTransitionsMs_[k];
                }
            }
            floatTransitionCount_ = keep;

            if (floatTransitionCount_ > policy_.floatMaxSwitchesPerMinute) {
                faultManager_.raiseFault(fault::FaultCode::FLOAT_EXCESSIVE_SWITCHING,
                                         fault::FaultSeverity::WARNING,
                                         fault::FaultConfidence::PROBABLE,
                                         fault::FaultSource::FLOAT_SENSOR, nowMs, fctx,
                                         static_cast<float>(floatTransitionCount_), 0.0f,
                                         "float_freq_high");
            } else {
                faultManager_.markConditionCleared(fault::FaultCode::FLOAT_EXCESSIVE_SWITCHING,
                                                   nowMs, fctx);
            }
        }

        // Pressure implausible sudden step-change supervision (Section 11)
        // Note: Stable constant pressure is NEVER treated as a fault!
        if (sm->sensorType == sensors::SensorType::PRESSURE_HX710 && sm->measurementValid &&
            sm->waterLevelPct.hasValue()) {
            const float curLvl = sm->waterLevelPct.value;
            if (hasLastPressureLevel_) {
                const float jump = fabsf(curLvl - lastPressureLevelPct_);
                if (jump > policy_.pressureMaxStepJumpPct) {
                    faultManager_.raiseFault(fault::FaultCode::PRESSURE_IMPLAUSIBLE_CHANGE,
                                             fault::FaultSeverity::ERROR,
                                             fault::FaultConfidence::PROBABLE,
                                             fault::FaultSource::PRESSURE_SENSOR, nowMs, fctx, jump,
                                             0.0f, "pressure_jump");
                } else {
                    faultManager_.markConditionCleared(
                        fault::FaultCode::PRESSURE_IMPLAUSIBLE_CHANGE, nowMs, fctx);
                }
            }
            lastPressureLevelPct_ = curLvl;
            hasLastPressureLevel_ = true;
        }
    }

    auto syncFlag = [&](fault::FaultCode code, bool present, fault::FaultSeverity sev,
                        fault::FaultConfidence conf, fault::FaultSource src) {
        if (present) {
            faultManager_.raiseFault(code, sev, conf, src, nowMs, fctx);
        } else {
            faultManager_.markConditionCleared(code, nowMs, fctx);
        }
    };

    syncFlag(fault::FaultCode::SENSOR_COMM_FAILURE, commFail, fault::FaultSeverity::ERROR,
             fault::FaultConfidence::CONFIRMED, fault::FaultSource::PRESSURE_SENSOR);
    syncFlag(fault::FaultCode::SENSOR_ADC_SATURATION, satFail, fault::FaultSeverity::ERROR,
             fault::FaultConfidence::CONFIRMED, fault::FaultSource::SENSOR_MANAGER);
    syncFlag(fault::FaultCode::SENSOR_CALIBRATION_INVALID, calFail, fault::FaultSeverity::ERROR,
             fault::FaultConfidence::CONFIRMED, fault::FaultSource::SENSOR_MANAGER);
    syncFlag(fault::FaultCode::SENSOR_STALE, staleFail, fault::FaultSeverity::ERROR,
             fault::FaultConfidence::CONFIRMED, fault::FaultSource::SENSOR_MANAGER);
    syncFlag(fault::FaultCode::REED_INVALID_RESISTANCE, reedResFail, fault::FaultSeverity::ERROR,
             fault::FaultConfidence::CONFIRMED, fault::FaultSource::REED_SENSOR);
    syncFlag(fault::FaultCode::REED_UNRECOGNIZED_RANGE, reedStepFail, fault::FaultSeverity::ERROR,
             fault::FaultConfidence::CONFIRMED, fault::FaultSource::REED_SENSOR);
    syncFlag(fault::FaultCode::PRESSURE_OUT_OF_RANGE, presRangeFail, fault::FaultSeverity::ERROR,
             fault::FaultConfidence::CONFIRMED, fault::FaultSource::PRESSURE_SENSOR);
    syncFlag(fault::FaultCode::PRESSURE_PNEUMATIC_LEAK_SUSPECTED, presLeakWarn,
             fault::FaultSeverity::WARNING, fault::FaultConfidence::SUSPECTED,
             fault::FaultSource::PRESSURE_SENSOR);
    syncFlag(fault::FaultCode::PRESSURE_DRIFT_SUSPECTED, presDriftWarn,
             fault::FaultSeverity::WARNING, fault::FaultConfidence::SUSPECTED,
             fault::FaultSource::PRESSURE_SENSOR);
    syncFlag(fault::FaultCode::FLOAT_INSTABILITY, floatChatter, fault::FaultSeverity::ERROR,
             fault::FaultConfidence::CONFIRMED, fault::FaultSource::FLOAT_SENSOR);
    syncFlag(fault::FaultCode::SENSOR_NOISE_EXCESSIVE, noiseWarn, fault::FaultSeverity::WARNING,
             fault::FaultConfidence::PROBABLE, fault::FaultSource::SENSOR_MANAGER);
    syncFlag(fault::FaultCode::SENSOR_UNAVAILABLE, unavailFail && !outSecondaryFallback,
             fault::FaultSeverity::ERROR, fault::FaultConfidence::CONFIRMED,
             fault::FaultSource::SENSOR_MANAGER);
}

void SafetyManager::evaluateFillingAndRuntime(const SafetyEvaluationInput& in, hal::TimeMs nowMs,
                                              const fault::FaultContextSnapshot& fctx) {
    const bool isRunning = (in.pumpTelemetry.pumpState == pump::PumpState::RUNNING);
    const sensors::SensorMeasurement& active = sensorManager_.getActiveMeasurement();
    const uint32_t maxAllowed = getMaxPermittedRuntimeSec(in.configuredMaxRuntimeSec);

    const diagnostics::FillingProgressResult fr =
        fillingEvaluator_.evaluate(isRunning, nowMs, active, maxAllowed);

    if (fr.abnormalDetected) {
        fault::FaultCode raisedCode = fr.faultCode;
        // Float-only max runtime -> FLOAT_RUNTIME_EXCEEDED (never misclassified as dry run!)
        if (raisedCode == fault::FaultCode::FILLING_DURATION_EXCEEDED &&
            active.sensorType == sensors::SensorType::FLOAT_SWITCH) {
            raisedCode = fault::FaultCode::FLOAT_RUNTIME_EXCEEDED;
        }
        const fault::FaultSeverity sev =
            (raisedCode == fault::FaultCode::FILLING_DURATION_EXCEEDED ||
             raisedCode == fault::FaultCode::FLOAT_RUNTIME_EXCEEDED)
                ? fault::FaultSeverity::CRITICAL
                : fault::FaultSeverity::ERROR;
        faultManager_.raiseFault(raisedCode, sev, fr.confidence,
                                 fault::FaultSource::FILLING_EVALUATOR, nowMs, fctx,
                                 fr.observedDeltaPct, static_cast<float>(fr.elapsedSec), fr.note);
    } else if (!isRunning) {
        // Once pump has stopped, abnormal filling faults become recovery-eligible (still latched!)
        faultManager_.markConditionCleared(fault::FaultCode::FILLING_PROGRESS_INSUFFICIENT, nowMs,
                                           fctx);
        faultManager_.markConditionCleared(fault::FaultCode::WATER_LEVEL_NOT_INCREASING, nowMs,
                                           fctx);
        faultManager_.markConditionCleared(fault::FaultCode::UNEXPECTED_LEVEL_DECREASE, nowMs,
                                           fctx);
        faultManager_.markConditionCleared(fault::FaultCode::FILLING_DURATION_EXCEEDED, nowMs,
                                           fctx);
        faultManager_.markConditionCleared(fault::FaultCode::FLOAT_RUNTIME_EXCEEDED, nowMs, fctx);
    }

    // Rapid cycling supervision
    if (in.configuredMaxStartsPerHour > 0U &&
        in.pumpTelemetry.startsInLastHour >= in.configuredMaxStartsPerHour) {
        faultManager_.raiseFault(fault::FaultCode::RAPID_CYCLING_LIMIT,
                                 fault::FaultSeverity::WARNING, fault::FaultConfidence::CONFIRMED,
                                 fault::FaultSource::PUMP_CONTROLLER, nowMs, fctx,
                                 static_cast<float>(in.pumpTelemetry.startsInLastHour));
    } else {
        faultManager_.markConditionCleared(fault::FaultCode::RAPID_CYCLING_LIMIT, nowMs, fctx);
    }
}

void SafetyManager::evaluateDryRunAndFeedback(const SafetyEvaluationInput& in, hal::TimeMs nowMs,
                                              const fault::FaultContextSnapshot& fctx) {
    // Dry-run hardware evidence (NEVER fabricate alarms when hardware is unavailable!)
    if (dryRunProvider_ != nullptr && dryRunProvider_->isHardwareAvailable()) {
        faultManager_.markConditionCleared(fault::FaultCode::DRY_RUN_PROTECTION_UNAVAILABLE, nowMs,
                                           fctx);
        const diagnostics::DryRunAssessment da = dryRunProvider_->evaluate();
        if (da.status == diagnostics::DryRunStatus::CONFIRMED_ALARM) {
            faultManager_.raiseFault(fault::FaultCode::DRY_RUN_ALARM,
                                     fault::FaultSeverity::CRITICAL,
                                     fault::FaultConfidence::CONFIRMED,
                                     fault::FaultSource::DRY_RUN_INTERFACE, nowMs, fctx, 0.0f, 0.0f,
                                     da.detail);
        } else {
            faultManager_.markConditionCleared(fault::FaultCode::DRY_RUN_ALARM, nowMs, fctx);
        }
    }

    // Pump contactor & electrical feedback (ONLY raise faults when supporting hardware exists!)
    if (feedbackProvider_ != nullptr) {
        const diagnostics::PumpHardwareFeedback fb =
            feedbackProvider_->evaluate(in.pumpTelemetry.commandedRelayOn);

        if (fb.contactorFeedbackAvailable) {
            if (fb.commandedOffButStillOperating) {
                faultManager_.raiseFault(fault::FaultCode::PUMP_FEEDBACK_STILL_OPERATING,
                                         fault::FaultSeverity::CRITICAL,
                                         fault::FaultConfidence::CONFIRMED,
                                         fault::FaultSource::HARDWARE_FEEDBACK, nowMs, fctx);
            } else {
                faultManager_.markConditionCleared(fault::FaultCode::PUMP_FEEDBACK_STILL_OPERATING,
                                                   nowMs, fctx);
            }
            if (fb.commandedOnButNotOperating) {
                faultManager_.raiseFault(fault::FaultCode::PUMP_FEEDBACK_NOT_OPERATING,
                                         fault::FaultSeverity::CRITICAL,
                                         fault::FaultConfidence::CONFIRMED,
                                         fault::FaultSource::HARDWARE_FEEDBACK, nowMs, fctx);
            } else {
                faultManager_.markConditionCleared(fault::FaultCode::PUMP_FEEDBACK_NOT_OPERATING,
                                                   nowMs, fctx);
            }
            if (fb.relayContactFailure) {
                faultManager_.raiseFault(fault::FaultCode::RELAY_CONTACT_FAILURE,
                                         fault::FaultSeverity::CRITICAL,
                                         fault::FaultConfidence::CONFIRMED,
                                         fault::FaultSource::HARDWARE_FEEDBACK, nowMs, fctx);
            } else {
                faultManager_.markConditionCleared(fault::FaultCode::RELAY_CONTACT_FAILURE, nowMs,
                                                   fctx);
            }
        }

        if (fb.electricalSensingAvailable) {
            if (fb.electricalOverload) {
                faultManager_.raiseFault(fault::FaultCode::ELECTRICAL_OVERLOAD,
                                         fault::FaultSeverity::CRITICAL,
                                         fault::FaultConfidence::CONFIRMED,
                                         fault::FaultSource::HARDWARE_FEEDBACK, nowMs, fctx);
            } else {
                faultManager_.markConditionCleared(fault::FaultCode::ELECTRICAL_OVERLOAD, nowMs,
                                                   fctx);
            }
            if (fb.electricalUnderload) {
                faultManager_.raiseFault(fault::FaultCode::ELECTRICAL_UNDERLOAD,
                                         fault::FaultSeverity::ERROR,
                                         fault::FaultConfidence::PROBABLE,
                                         fault::FaultSource::HARDWARE_FEEDBACK, nowMs, fctx);
            } else {
                faultManager_.markConditionCleared(fault::FaultCode::ELECTRICAL_UNDERLOAD, nowMs,
                                                   fctx);
            }
            if (fb.supplyVoltageAbnormal) {
                faultManager_.raiseFault(fault::FaultCode::SUPPLY_VOLTAGE_ABNORMAL,
                                         fault::FaultSeverity::CRITICAL,
                                         fault::FaultConfidence::CONFIRMED,
                                         fault::FaultSource::HARDWARE_FEEDBACK, nowMs, fctx);
            } else {
                faultManager_.markConditionCleared(fault::FaultCode::SUPPLY_VOLTAGE_ABNORMAL, nowMs,
                                                   fctx);
            }
        }
    }
}

SafetyDecision SafetyManager::evaluate(const SafetyEvaluationInput& input) {
    const hal::TimeMs nowMs              = clock_.millis();
    const fault::FaultContextSnapshot fc = buildFaultCtx(input);
    lastFaultCtx_                        = fc;

    if (!initialized_) {
        SafetyDecision d{};
        d.safetyState            = SafetyState::INITIALIZING;
        d.rejectionReason        = SafetyRejectionReason::INVALID_CONFIGURATION;
        d.decisionTimestampMs    = nowMs;
        lastDecision_            = d;
        return d;
    }

    // Update restart cooldown expiry (rollover-safe)
    if (restartRestrictionActive_ &&
        (nowMs - restartRestrictionStartMs_) >= (restartRestrictionSec_ * 1000UL)) {
        restartRestrictionActive_ = false;
        recoveryPending_          = false;
    }

    evaluateSystemHealth(input, nowMs, fc);
    evaluateConfigAndStorage(input, nowMs, fc);

    bool highOverflowActive = false;
    bool secondaryFallback  = false;
    evaluateSensorsAndOverflow(input, nowMs, fc, highOverflowActive, secondaryFallback);
    overflowHighActive_      = highOverflowActive;
    secondaryFallbackActive_ = secondaryFallback;

    evaluateFillingAndRuntime(input, nowMs, fc);
    evaluateDryRunAndFeedback(input, nowMs, fc);

    // Optional bounded auto-retry (disabled by default in Phase 5)
    faultManager_.tryAutoRetry(nowMs, fc);

    const bool pumpRunning = (input.pumpTelemetry.pumpState == pump::PumpState::RUNNING ||
                              input.pumpTelemetry.commandedRelayOn);
    const bool lockoutFault = emergencyStopped_ || faultManager_.hasActiveLockoutFault();
    const bool stopFault    = lockoutFault || overflowHighActive_ ||
                              faultManager_.hasActiveStopPumpFault();
    const bool inhibitFault = stopFault || faultManager_.hasActiveInhibitStartFault() ||
                              restartRestrictionActive_ || input.configInProgress;

    const SafetyState prevState = state_;
    bool shutdownNow            = false;

    if (pumpRunning && stopFault) {
        state_      = SafetyState::SHUTDOWN_REQUIRED;
        shutdownNow = true;
        invokeImmediateShutdown(nowMs, fc,
                                emergencyStopped_ ? "safety_estop" : "safety_fault_shutdown");
        if (lockoutFault) {
            state_ = SafetyState::LOCKOUT;
        }
    } else if (lockoutFault) {
        state_ = SafetyState::LOCKOUT;
    } else if (recoveryPending_) {
        state_ = SafetyState::RECOVERY_PENDING;
    } else if (inhibitFault) {
        state_ = SafetyState::RESTRICTED;
    } else if (secondaryFallbackActive_ ||
               faultManager_.getHighestActiveSeverity() == fault::FaultSeverity::WARNING) {
        state_ = SafetyState::DEGRADED;
    } else {
        state_ = SafetyState::NORMAL;
    }

    if (state_ == SafetyState::LOCKOUT && prevState != SafetyState::LOCKOUT) {
        const fault::FaultRecord* top = faultManager_.getHighestPriorityActiveFault();
        faultManager_.logSafetyEvent(fault::SafetyEventType::LOCKOUT_ENTERED,
                                     top != nullptr ? top->code : fault::FaultCode::EMERGENCY_STOP_ACTIVE,
                                     fault::FaultSeverity::CRITICAL,
                                     fault::FaultConfidence::CONFIRMED, nowMs, fc, "lockout", true);
    }

    // Build structured SafetyDecision
    SafetyDecision d{};
    d.safetyState              = state_;
    d.shutdownRequired         = shutdownNow || (pumpRunning && stopFault);
    d.lockoutRequired          = lockoutFault;
    d.maxPermittedRuntimeSec   = getMaxPermittedRuntimeSec(input.configuredMaxRuntimeSec);
    d.requiredRecoveryAction   = faultManager_.getRequiredRecoveryAction();
    d.decisionTimestampMs      = nowMs;

    const size_t totalActive = faultManager_.getActiveCount();
    d.activeFaultCount       = totalActive;
    for (size_t i = 0U; i < totalActive && i < kMaxDecisionFaultIds; ++i) {
        const fault::FaultRecord* r = faultManager_.getActiveFault(i);
        d.activeFaultIds[i]         = (r != nullptr) ? r->faultId : 0U;
    }

    // Evaluate start & continue authorization consistently
    SafetyAuthorizationContext simCtx{};
    simCtx.configValid            = input.configValid;
    simCtx.installationVerified   = installationVerified_;
    simCtx.configInProgress       = input.configInProgress;
    simCtx.faultLockoutActive     = (state_ == SafetyState::LOCKOUT);
    simCtx.restartDelayActive     = restartRestrictionActive_;
    simCtx.runtimeLimitExceeded   = false;
    simCtx.isManualRequest        = false;
    simCtx.isPhysicalRelay        = !isSimulationInstance_;
    simCtx.activeMeasurement      = &sensorManager_.getActiveMeasurement();
    simCtx.consistencyStatus      = sensorManager_.getConsistencyReport().status;
    simCtx.unresolvedDisagreement = sensorManager_.getConsistencyReport().unresolvedDisagreement;

    const SafetyAuthorizationResult startRes = authorizeStart(simCtx);
    const SafetyAuthorizationResult contRes  = authorizeContinueRunning(simCtx);
    d.startPermitted                         = startRes.permitted;
    d.continueRunningPermitted               = contRes.permitted;
    d.rejectionReason                        = startRes.permitted ? SafetyRejectionReason::NONE
                                                                  : startRes.reason;
    lastDecision_ = d;
    return d;
}

SafetyAuthorizationResult SafetyManager::authorizeStart(
    const SafetyAuthorizationContext& ctx) const {
    if (!initialized_) {
        return {false, SafetyRejectionReason::INVALID_CONFIGURATION};
    }
    if (emergencyStopped_) {
        return {false, SafetyRejectionReason::EMERGENCY_STOP_ACTIVE};
    }
    if (ctx.isPhysicalRelay && !policy_.productionPhysicalRelayAllowed) {
        return {false, SafetyRejectionReason::PRODUCTION_RELAY_PROHIBITED};
    }
    if (ctx.activeMeasurement != nullptr &&
        ctx.activeMeasurement->source == sensors::MeasurementSource::SIMULATED &&
        !policy_.allowSimulatedOperation) {
        return {false, SafetyRejectionReason::SIMULATED_SOURCE_FORBIDDEN};
    }
    if (ctx.faultLockoutActive || state_ == SafetyState::LOCKOUT ||
        state_ == SafetyState::SHUTDOWN_REQUIRED || faultManager_.hasActiveLockoutFault()) {
        return {false, SafetyRejectionReason::FAULT_LOCKOUT_ACTIVE};
    }
    if (ctx.configInProgress || maintenanceInhibited_) {
        return {false, SafetyRejectionReason::CONFIGURATION_IN_PROGRESS};
    }
    if (!ctx.configValid || !lastConfigValid_) {
        return {false, SafetyRejectionReason::INVALID_CONFIGURATION};
    }
    if (!installationVerified_ || !ctx.installationVerified) {
        return {false, SafetyRejectionReason::INSTALLATION_NOT_VERIFIED};
    }
    if (overflowHighActive_) {
        return {false, SafetyRejectionReason::HARDWARE_INTERLOCK_UNVERIFIED};
    }
    if (ctx.runtimeLimitExceeded) {
        return {false, SafetyRejectionReason::MAX_RUNTIME_EXCEEDED};
    }
    if (ctx.restartDelayActive || restartRestrictionActive_ ||
        state_ == SafetyState::RECOVERY_PENDING) {
        return {false, SafetyRejectionReason::RESTART_DELAY_ACTIVE};
    }
    if (ctx.consistencyStatus == sensors::ConsistencyStatus::DISCREPANCY_CONFIRMED &&
        ctx.unresolvedDisagreement) {
        return {false, SafetyRejectionReason::CRITICAL_SENSOR_DISAGREEMENT};
    }
    if (faultManager_.hasActiveStopPumpFault() || faultManager_.hasActiveInhibitStartFault()) {
        return {false, SafetyRejectionReason::FAULT_LOCKOUT_ACTIVE};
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

SafetyAuthorizationResult SafetyManager::authorizeContinueRunning(
    const SafetyAuthorizationContext& ctx) const {
    if (!initialized_) {
        return {false, SafetyRejectionReason::INVALID_CONFIGURATION};
    }
    if (emergencyStopped_) {
        return {false, SafetyRejectionReason::EMERGENCY_STOP_ACTIVE};
    }
    if (ctx.isPhysicalRelay && !policy_.productionPhysicalRelayAllowed) {
        return {false, SafetyRejectionReason::PRODUCTION_RELAY_PROHIBITED};
    }
    if (ctx.activeMeasurement != nullptr &&
        ctx.activeMeasurement->source == sensors::MeasurementSource::SIMULATED &&
        !policy_.allowSimulatedOperation) {
        return {false, SafetyRejectionReason::SIMULATED_SOURCE_FORBIDDEN};
    }
    if (ctx.faultLockoutActive || state_ == SafetyState::LOCKOUT ||
        state_ == SafetyState::SHUTDOWN_REQUIRED || faultManager_.hasActiveLockoutFault()) {
        return {false, SafetyRejectionReason::FAULT_LOCKOUT_ACTIVE};
    }
    if (ctx.configInProgress || maintenanceInhibited_) {
        return {false, SafetyRejectionReason::CONFIGURATION_IN_PROGRESS};
    }
    if (!ctx.configValid || !lastConfigValid_) {
        return {false, SafetyRejectionReason::INVALID_CONFIGURATION};
    }
    if (overflowHighActive_) {
        return {false, SafetyRejectionReason::HARDWARE_INTERLOCK_UNVERIFIED};
    }
    if (ctx.runtimeLimitExceeded) {
        return {false, SafetyRejectionReason::MAX_RUNTIME_EXCEEDED};
    }
    if (ctx.consistencyStatus == sensors::ConsistencyStatus::DISCREPANCY_CONFIRMED &&
        ctx.unresolvedDisagreement) {
        return {false, SafetyRejectionReason::CRITICAL_SENSOR_DISAGREEMENT};
    }
    if (faultManager_.hasActiveStopPumpFault()) {
        return {false, SafetyRejectionReason::FAULT_LOCKOUT_ACTIVE};
    }
    if (ctx.activeMeasurement == nullptr) {
        return {false, SafetyRejectionReason::SENSOR_UNAVAILABLE};
    }
    if (ctx.activeMeasurement->health == sensors::SensorHealthState::STALE) {
        return {false, SafetyRejectionReason::SENSOR_STALE};
    }
    if (ctx.activeMeasurement->health == sensors::SensorHealthState::CALIBRATION_REQUIRED) {
        return {false, SafetyRejectionReason::CALIBRATION_REQUIRED};
    }
    if (!ctx.activeMeasurement->measurementValid) {
        return {false, SafetyRejectionReason::SENSOR_UNAVAILABLE};
    }
    return {true, SafetyRejectionReason::NONE};
}

void SafetyManager::triggerEmergencyStop(hal::TimeMs nowMs) {
    emergencyStopped_ = true;
    state_            = SafetyState::LOCKOUT;
    faultManager_.raiseFault(fault::FaultCode::EMERGENCY_STOP_ACTIVE,
                             fault::FaultSeverity::CRITICAL, fault::FaultConfidence::CONFIRMED,
                             fault::FaultSource::SAFETY_MANAGER, nowMs, lastFaultCtx_);
    faultManager_.logSafetyEvent(fault::SafetyEventType::EMERGENCY_SHUTDOWN_REQUESTED,
                                 fault::FaultCode::EMERGENCY_STOP_ACTIVE,
                                 fault::FaultSeverity::CRITICAL,
                                 fault::FaultConfidence::CONFIRMED, nowMs, lastFaultCtx_,
                                 "emergency_stop", true);
    invokeImmediateShutdown(nowMs, lastFaultCtx_, "emergency_stop");
}

bool SafetyManager::clearEmergencyStop(bool authorized) {
    if (!authorized) {
        return false;
    }
    emergencyStopped_ = false;
    faultManager_.markConditionCleared(fault::FaultCode::EMERGENCY_STOP_ACTIVE, clock_.millis(),
                                       lastFaultCtx_);
    return true;
}

bool SafetyManager::isLockoutActive() const {
    return emergencyStopped_ || state_ == SafetyState::LOCKOUT ||
           state_ == SafetyState::SHUTDOWN_REQUIRED || faultManager_.hasActiveLockoutFault();
}

bool SafetyManager::requestFaultReset(bool authorized) {
    const hal::TimeMs nowMs = clock_.millis();
    faultManager_.logSafetyEvent(fault::SafetyEventType::RECOVERY_ATTEMPTED,
                                 fault::FaultCode::NONE, fault::FaultSeverity::INFO,
                                 fault::FaultConfidence::CONFIRMED, nowMs, lastFaultCtx_,
                                 "reset_attempt", true);

    if (!authorized) {
        faultManager_.logSafetyEvent(fault::SafetyEventType::RECOVERY_REJECTED,
                                     fault::FaultCode::NONE, fault::FaultSeverity::WARNING,
                                     fault::FaultConfidence::CONFIRMED, nowMs, lastFaultCtx_,
                                     "unauthorized", true);
        return false;
    }

    if (!lastConfigValid_) {
        faultManager_.logSafetyEvent(fault::SafetyEventType::RECOVERY_REJECTED,
                                     fault::FaultCode::CONFIG_INVALID,
                                     fault::FaultSeverity::WARNING,
                                     fault::FaultConfidence::CONFIRMED, nowMs, lastFaultCtx_,
                                     "config_invalid", true);
        return false;
    }

    // If E-stop was triggered, mark E-stop condition cleared only on explicit authorized reset.
    if (emergencyStopped_) {
        clearEmergencyStop(true);
    }

    // Ensure all latched / lockout conditions have actually cleared before allowing reset!
    if (!faultManager_.areAllLockoutFaultsRecoveryEligible()) {
        faultManager_.logSafetyEvent(fault::SafetyEventType::RECOVERY_REJECTED,
                                     fault::FaultCode::NONE, fault::FaultSeverity::WARNING,
                                     fault::FaultConfidence::CONFIRMED, nowMs, lastFaultCtx_,
                                     "condition_still_active", true);
        return false;
    }

    faultManager_.clearEligibleFaults(true, nowMs, lastFaultCtx_);

    if (faultManager_.hasActiveLockoutFault()) {
        faultManager_.logSafetyEvent(fault::SafetyEventType::RECOVERY_REJECTED,
                                     fault::FaultCode::NONE, fault::FaultSeverity::WARNING,
                                     fault::FaultConfidence::CONFIRMED, nowMs, lastFaultCtx_,
                                     "lockout_remains", true);
        return false;
    }

    // Enter RECOVERY_PENDING with conservative restart restriction; NEVER starts pump!
    recoveryPending_           = true;
    restartRestrictionActive_  = true;
    restartRestrictionStartMs_ = nowMs;
    restartRestrictionSec_     = 10UL;  // Brief conservative recovery stabilization window
    state_                     = SafetyState::RECOVERY_PENDING;

    faultManager_.logSafetyEvent(fault::SafetyEventType::LOCKOUT_CLEARED, fault::FaultCode::NONE,
                                 fault::FaultSeverity::INFO, fault::FaultConfidence::CONFIRMED,
                                 nowMs, lastFaultCtx_, "lockout_cleared", true);
    return true;
}

uint32_t SafetyManager::getMaxPermittedRuntimeSec(uint32_t configuredMaxSec) const {
    uint32_t cap = (configuredMaxSec == 0UL || configuredMaxSec > app_config::PUMP_HARD_MAX_RUNTIME_SEC)
                       ? app_config::PUMP_HARD_MAX_RUNTIME_SEC
                       : configuredMaxSec;
    if (state_ == SafetyState::DEGRADED || secondaryFallbackActive_) {
        if (policy_.degradedMaxRuntimeSec < cap) {
            cap = policy_.degradedMaxRuntimeSec;
        }
    }
    return cap;
}

bool SafetyManager::acknowledgeFault(uint32_t faultId) {
    return faultManager_.acknowledgeFault(faultId, clock_.millis(), lastFaultCtx_);
}

size_t SafetyManager::acknowledgeAllActiveFaults() {
    return faultManager_.acknowledgeAllActive(clock_.millis(), lastFaultCtx_);
}

PredictiveAuthorizationResult SafetyManager::evaluatePredictiveProposal(
    const PredictivePumpingProposal& proposal) const {
    const hal::TimeMs nowMs = clock_.millis();

    // Production hard boundary: physical predictive activation remains strictly DISABLED (DEC-SEC-04).
    const bool simPermitted =
        isSimulationInstance_ && policy_.simulationPredictiveAllowed && !proposal.isPhysicalRelay;
    if (!policy_.predictiveActivationAllowed && !simPermitted) {
        return {false, 0UL, PredictiveRejectionReason::PREDICTIVE_MODE_DISABLED};
    }
    if (proposal.isPhysicalRelay) {
        return {false, 0UL, PredictiveRejectionReason::PHYSICAL_PREDICTIVE_PROHIBITED};
    }
    if (isLockoutActive()) {
        return {false, 0UL, PredictiveRejectionReason::LOCKOUT_ACTIVE};
    }
    if (faultManager_.getHighestActiveSeverity() == fault::FaultSeverity::CRITICAL) {
        return {false, 0UL, PredictiveRejectionReason::ACTIVE_CRITICAL_FAULT};
    }
    if (overflowHighActive_ || proposal.highLevelSafetyActive) {
        return {false, 0UL, PredictiveRejectionReason::HIGH_LEVEL_SAFETY_ACTIVE};
    }
    if (getRestartRestrictionRemainingSec() > 0UL) {
        return {false, 0UL, PredictiveRejectionReason::RESTART_RESTRICTION_ACTIVE};
    }
    if (!installationVerified_) {
        return {false, 0UL, PredictiveRejectionReason::INSTALLATION_UNVERIFIED};
    }
    if (!lastConfigValid_) {
        return {false, 0UL, PredictiveRejectionReason::CONFIG_INVALID};
    }
    if (proposal.configRevision != 0UL && lastConfigRevision_ != 0UL &&
        proposal.configRevision != lastConfigRevision_) {
        return {false, 0UL, PredictiveRejectionReason::CONFIG_REVISION_MISMATCH};
    }
    if (!proposal.modelReady) {
        return {false, 0UL, PredictiveRejectionReason::MODEL_NOT_READY};
    }
    if (proposal.expiresAtMs != 0UL &&
        static_cast<int32_t>(nowMs - proposal.expiresAtMs) > 0) {
        return {false, 0UL, PredictiveRejectionReason::RECOMMENDATION_EXPIRED};
    }
    if (proposal.supportingHistoryCycles < app_config::PRED_MIN_VALID_SESSIONS) {
        return {false, 0UL, PredictiveRejectionReason::INSUFFICIENT_HISTORY};
    }
    if (proposal.predictionConfidencePct < app_config::PRED_MIN_READY_CONFIDENCE_PCT) {
        return {false, 0UL, PredictiveRejectionReason::LOW_CONFIDENCE};
    }
    if ((proposal.upperLevelBoundPct - proposal.lowerLevelBoundPct) >
        app_config::PRED_MAX_UNCERTAINTY_BAND_PCT) {
        return {false, 0UL, PredictiveRejectionReason::EXCESSIVE_UNCERTAINTY};
    }
    if (proposal.predictionAgeMs > app_config::PRED_MAX_RECOMMENDATION_AGE_MS) {
        return {false, 0UL, PredictiveRejectionReason::STALE_PREDICTION};
    }
    if (proposal.proposedDurationSec == 0UL ||
        proposal.proposedDurationSec > proposal.maxPermittedDurationSec) {
        return {false, 0UL, PredictiveRejectionReason::RUNTIME_EXCEEDS_CAP};
    }

    // Independent hardware overflow & dry-run protection are mandatory for predictive pumping.
    const bool hasOverflowHw =
        proposal.independentOverflowAvailable ||
        (capabilityRegistry_ != nullptr &&
         capabilityRegistry_->isAvailable(hal::CapabilityId::OVERFLOW_INTERLOCK));
    const bool hasDryRunHw =
        proposal.dryRunProtectionAvailable ||
        (dryRunProvider_ != nullptr && dryRunProvider_->evaluate().hardwareAvailable);

    if (!hasOverflowHw || !hasDryRunHw) {
        return {false, 0UL, PredictiveRejectionReason::INDEPENDENT_PROTECTION_UNAVAILABLE};
    }

    // Only reachable in isolated mock simulation (!proposal.isPhysicalRelay && simPermitted).
    uint32_t cap = getMaxPermittedRuntimeSec(proposal.maxPermittedDurationSec);
    if (proposal.proposedDurationSec < cap) {
        cap = proposal.proposedDurationSec;
    }
    return {true, cap, PredictiveRejectionReason::NONE};
}

void SafetyManager::reportConfigurationCorruption(uint32_t configRevision) {
    const hal::TimeMs nowMs      = clock_.millis();
    lastFaultCtx_.configRevision = configRevision;
    faultManager_.raiseFault(fault::FaultCode::CONFIG_CORRUPTED, fault::FaultSeverity::CRITICAL,
                             fault::FaultConfidence::CONFIRMED, fault::FaultSource::STORAGE, nowMs,
                             lastFaultCtx_);
    faultManager_.logSafetyEvent(fault::SafetyEventType::CONFIG_SAFETY_VALIDATION_FAILED,
                                 fault::FaultCode::CONFIG_CORRUPTED,
                                 fault::FaultSeverity::CRITICAL,
                                 fault::FaultConfidence::CONFIRMED, nowMs, lastFaultCtx_,
                                 "nvs_crc_corrupt", true);
    state_ = SafetyState::LOCKOUT;
}

void SafetyManager::reportStorageFailure(uint32_t configRevision) {
    const hal::TimeMs nowMs      = clock_.millis();
    lastFaultCtx_.configRevision = configRevision;
    if (systemHealth_ != nullptr) {
        systemHealth_->reportStorageError();
    }
    faultManager_.raiseFault(fault::FaultCode::STORAGE_FAILURE, fault::FaultSeverity::ERROR,
                             fault::FaultConfidence::CONFIRMED, fault::FaultSource::STORAGE, nowMs,
                             lastFaultCtx_);
}

void SafetyManager::reportDisplayCommError() {
    faultManager_.raiseFault(fault::FaultCode::DISPLAY_COMM_ERROR, fault::FaultSeverity::WARNING,
                             fault::FaultConfidence::CONFIRMED, fault::FaultSource::SYSTEM_HEALTH,
                             clock_.millis(), lastFaultCtx_);
}

uint32_t SafetyManager::getRestartRestrictionRemainingSec() const {
    if (!restartRestrictionActive_) {
        return 0UL;
    }
    const hal::TimeMs elapsed = clock_.millis() - restartRestrictionStartMs_;
    const hal::TimeMs limitMs = restartRestrictionSec_ * 1000UL;
    if (elapsed >= limitMs) {
        return 0UL;
    }
    return (limitMs - elapsed + 999UL) / 1000UL;
}

SafetyTelemetrySnapshot SafetyManager::getTelemetrySnapshot() const {
    SafetyTelemetrySnapshot t{};
    t.safetyState                = state_;
    t.startAuthorized            = lastDecision_.startPermitted;
    t.continueRunningAuthorized  = lastDecision_.continueRunningPermitted;
    t.shutdownRequired           = lastDecision_.shutdownRequired;
    t.lockoutActive              = isLockoutActive();
    t.recoveryEligible           = faultManager_.areAllLockoutFaultsRecoveryEligible();
    t.rejectionReason            = lastDecision_.rejectionReason;
    t.requiredRecoveryAction     = faultManager_.getRequiredRecoveryAction();

    t.activeFaultCount           = faultManager_.getActiveCount();
    const fault::FaultRecord* top = faultManager_.getHighestPriorityActiveFault();
    if (top != nullptr) {
        t.highestFaultCode             = top->code;
        t.highestFaultSeverity         = top->severity;
        t.highestFaultConfidence       = top->confidence;
        t.highestFaultAcknowledged     = top->acknowledged;
        t.highestFaultCorrectiveAction = top->recommendedAction;
    } else {
        t.highestFaultCode             = fault::FaultCode::NONE;
        t.highestFaultSeverity         = fault::FaultSeverity::INFO;
        t.highestFaultConfidence       = fault::FaultConfidence::CONFIRMED;
        t.highestFaultAcknowledged     = true;
        t.highestFaultCorrectiveAction = "None";
    }

    t.activeSensorHealth              = sensorManager_.getActiveMeasurement().health;
    t.maxPermittedRuntimeSec          = getMaxPermittedRuntimeSec(lastConfiguredMaxRuntimeSec_);
    t.restartRestrictionRemainingSec  = getRestartRestrictionRemainingSec();

    t.independentOverflowHwAvailable =
        (capabilityRegistry_ != nullptr &&
         capabilityRegistry_->isAvailable(hal::CapabilityId::OVERFLOW_INTERLOCK));
    if (dryRunProvider_ != nullptr) {
        const diagnostics::DryRunAssessment da = dryRunProvider_->evaluate();
        t.dryRunHwAvailable                    = da.hardwareAvailable;
        t.dryRunStatus                         = da.status;
    } else {
        t.dryRunHwAvailable = false;
        t.dryRunStatus      = diagnostics::DryRunStatus::UNAVAILABLE;
    }

    if (feedbackProvider_ != nullptr) {
        t.contactorFeedbackAvailable = feedbackProvider_->isContactorFeedbackAvailable();
        t.electricalSensingAvailable = feedbackProvider_->isElectricalSensingAvailable();
        t.pumpFeedbackState          = feedbackProvider_->evaluate(false).state;
    } else {
        t.contactorFeedbackAvailable = false;
        t.electricalSensingAvailable = false;
        t.pumpFeedbackState          = diagnostics::PumpFeedbackState::NOT_AVAILABLE;
    }

    t.physicalRelayActivationPermitted = false;
    t.predictiveActivationPermitted    = false;

    if (systemHealth_ != nullptr) {
        const syshealth::SystemHealthSnapshot sh = systemHealth_->getSnapshot();
        t.lastResetReason                        = sh.resetReason;
        t.freeHeapBytes                          = sh.freeHeapBytes;
        t.minFreeHeapBytes                       = sh.minFreeHeapBytes;
        t.lastLoopDurationUs                     = sh.lastLoopDurationUs;
        t.maxLoopDurationUs                      = sh.maxLoopDurationUs;
        t.missedLoopDeadlines                    = sh.missedDeadlineCount;
        t.watchdogEnabled                        = sh.watchdogEnabled;
    } else {
        t.lastResetReason = syshealth::SystemResetReason::UNKNOWN;
    }

    t.lastShutdownLatencyUs   = lastShutdownLatencyUs_;
    t.lastDecisionTimestampMs = lastDecision_.decisionTimestampMs;
    return t;
}

}  // namespace safety
}  // namespace tankview
