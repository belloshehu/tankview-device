#include "feature_config.h"
#if ENABLE_EXTENDED_DIAGNOSTICS

#include "PredictiveMaintenanceEngine.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "IKeyValueStore.h"
#include "ResourceManager.h"

namespace tankview {
namespace maintenance {

PredictiveMaintenanceEngine::PredictiveMaintenanceEngine(
    const hal::IClock& clock, storage::IKeyValueStore* kvStore,
    const resources::ResourceManager* resourceManager,
    const IElectricalDiagnosticExtension* elecExt)
    : clock_(clock),
      kvStore_(kvStore),
      resourceManager_(resourceManager),
      elecExt_(elecExt),
      cfg_(MaintenanceEngineConfig::createDefault()),
      nextFindingId_(1UL),
      notifHead_(0U),
      notifCount_(0U),
      nextNotifId_(1UL),
      primarySensor_(sensors::SensorType::FLOAT_SWITCH),
      secondarySensor_(sensors::SensorType::NONE),
      primaryCalibrated_(true),
      wallClockSynced_(false),
      activeConfigRev_(1UL),
      activeModelRev_(1UL),
      eligibleSessions_(0UL),
      excludedSessions_(0UL),
      lastPumpStartUptimeSec_(0UL),
      shortCycleStreak_(0U),
      runtimeLimitStreak_(0U),
      stuckObservationStreak_(0U),
      disagreementStreak_(0U),
      floatInstabilityStreak_(0U),
      reedNoiseStreak_(0U),
      pressureTimeoutStreak_(0U),
      pressureDriftStreak_(0U),
      startsInWindow_(0U),
      startWindowOriginSec_(0UL),
      lastCheckpointMs_(0UL),
      dirtyForCheckpoint_(false),
      resourceDeferred_(false),
      lastProcessDurationUs_(0UL) {
    memset(findings_, 0, sizeof(findings_));
    memset(notifications_, 0, sizeof(notifications_));
    memset(lastNotifMsByCode_, 0, sizeof(lastNotifMsByCode_));
    memset(&cachedStatus_, 0, sizeof(cachedStatus_));
    refreshHealthSummary();
}

void PredictiveMaintenanceEngine::init(const MaintenanceEngineConfig& cfg) {
    cfg_ = cfg;
    scheduler_.init(kvStore_);
    refreshHealthSummary();
}

void PredictiveMaintenanceEngine::setConfig(const MaintenanceEngineConfig& cfg) {
    cfg_ = cfg;
    if (cfg_.persistenceRequired == 0U) {
        cfg_.persistenceRequired = 1U;
    }
    if (cfg_.fillDurationWarnPct < 10.0f) {
        cfg_.fillDurationWarnPct = 10.0f;
    }
    if (cfg_.fillRateWarnDropPct < 10.0f) {
        cfg_.fillRateWarnDropPct = 10.0f;
    }
    refreshHealthSummary();
}

DiagnosticConfidence PredictiveMaintenanceEngine::computeConfidence(
    BaselineReadinessState readiness, uint16_t hits, bool calibrated,
    uint16_t evidenceFlags) const {
    if (readiness == BaselineReadinessState::BSTATE_UNTRAINED ||
        readiness == BaselineReadinessState::BSTATE_COLLECTING_DATA) {
        return DiagnosticConfidence::DCONF_VERY_LOW;
    }
    uint8_t score = 1U;
    if (readiness == BaselineReadinessState::BSTATE_READY) {
        score += 1U;
    }
    if (calibrated) {
        score += 1U;
    }
    if (hits >= 3U) {
        score += 1U;
    }
    // Count distinct evidence bits without double-counting correlated pump duration/rate signals
    const bool hasPumpEvidence = (evidenceFlags & 0x0003U) != 0U;
    const bool hasIndepEvidence = (evidenceFlags & 0xFFFCU) != 0U;
    if (hasPumpEvidence && hasIndepEvidence) {
        score += 1U;
    }
    if (score >= 5U) {
        return DiagnosticConfidence::DCONF_HIGH;
    }
    if (score == 4U) {
        return DiagnosticConfidence::DCONF_MODERATE;
    }
    if (score == 3U) {
        return DiagnosticConfidence::DCONF_LOW;
    }
    return DiagnosticConfidence::DCONF_VERY_LOW;
}

void PredictiveMaintenanceEngine::emitNotification(DiagnosticNotificationType type,
                                                   DiagnosticSeverity sev, DiagnosticCode code,
                                                   uint32_t findingId, uint32_t uptimeSec) {
    const size_t   bucket = static_cast<size_t>(code) % 8U;
    const uint32_t nowMs  = static_cast<uint32_t>(clock_.millis());
    if (type != DiagnosticNotificationType::DNOTIF_IMPROVEMENT &&
        lastNotifMsByCode_[bucket] != 0UL &&
        (nowMs - lastNotifMsByCode_[bucket]) < app_config::DIAG_NOTIFICATION_COOLDOWN_MS) {
        return;  // Deduplication cooldown prevents alert storms!
    }
    lastNotifMsByCode_[bucket] = nowMs;

    DiagnosticNotificationEvent& ev = notifications_[notifHead_];
    ev.inUse                        = true;
    ev.eventId                      = nextNotifId_++;
    ev.type                         = type;
    ev.severity                     = sev;
    ev.code                         = code;
    ev.findingId                    = findingId;
    ev.timestampSec                 = uptimeSec;
    notifHead_                      = (notifHead_ + 1U) % app_config::DIAG_MAX_NOTIFICATIONS;
    if (notifCount_ < app_config::DIAG_MAX_NOTIFICATIONS) {
        ++notifCount_;
    }
}

DiagnosticFinding* PredictiveMaintenanceEngine::upsertFinding(
    DiagnosticCode code, DiagnosticSeverity sev, DiagnosticConfidence conf, float baselineVal,
    float currentVal, float devPct, uint32_t uptimeSec, uint16_t evidenceFlag,
    bool requestSafetyEval) {
    // 1. Check existing finding with same code (or correlated pump performance group: 100/101/103!)
    DiagnosticFinding* slot = nullptr;
    for (size_t i = 0U; i < app_config::DIAG_MAX_FINDINGS; ++i) {
        if (!findings_[i].inUse) {
            continue;
        }
        const bool exactMatch = (findings_[i].code == code);
        const bool correlatedPumpGroup =
            (code == DiagnosticCode::DCODE_PUMP_NET_FILL_RATE_DECLINING ||
             code == DiagnosticCode::DCODE_PUMP_FILL_DURATION_INCREASING ||
             code == DiagnosticCode::DCODE_PUMP_POSSIBLE_RESTRICTION) &&
            (findings_[i].code == DiagnosticCode::DCODE_PUMP_NET_FILL_RATE_DECLINING ||
             findings_[i].code == DiagnosticCode::DCODE_PUMP_FILL_DURATION_INCREASING ||
             findings_[i].code == DiagnosticCode::DCODE_PUMP_POSSIBLE_RESTRICTION);
        if (exactMatch || correlatedPumpGroup) {
            slot = &findings_[i];
            break;
        }
    }

    if (slot == nullptr) {
        for (size_t i = 0U; i < app_config::DIAG_MAX_FINDINGS; ++i) {
            if (!findings_[i].inUse || findings_[i].status == FindingStatus::FSTAT_RESOLVED ||
                findings_[i].status == FindingStatus::FSTAT_INVALIDATED) {
                slot = &findings_[i];
                memset(slot, 0, sizeof(*slot));
                slot->inUse            = true;
                slot->findingId        = nextFindingId_++;
                slot->code             = code;
                slot->category         = getDiagnosticDescriptor(code).category;
                slot->firstObservedSec = uptimeSec;
                slot->status           = FindingStatus::FSTAT_DETECTED;
                break;
            }
        }
    }
    if (slot == nullptr) {
        return nullptr;
    }

    const FindingStatus prevStatus = slot->status;
    slot->lastObservedSec          = uptimeSec;
    ++slot->observationCount;
    ++slot->consecutiveHits;
    slot->baselineValue  = baselineVal;
    slot->currentValue   = currentVal;
    slot->deviationPct   = devPct;
    slot->configRevision = activeConfigRev_;
    slot->modelRevision  = activeModelRev_;
    slot->evidenceFlags |= evidenceFlag;
    slot->severity       = sev;
    slot->confidence     = conf;
    if (requestSafetyEval) {
        slot->safetyEvaluationRequested = true;
    }

    // Persistence & hysteresis lifecycle transitions (Section 11 & 32)
    if (prevStatus == FindingStatus::FSTAT_RESOLVED) {
        slot->status = FindingStatus::FSTAT_RECURRED;
        emitNotification(DiagnosticNotificationType::DNOTIF_RECURRENCE, sev, slot->code,
                         slot->findingId, uptimeSec);
    } else if (slot->consecutiveHits >= cfg_.persistenceRequired) {
        if (prevStatus == FindingStatus::FSTAT_DETECTED ||
            prevStatus == FindingStatus::FSTAT_MONITORING ||
            prevStatus == FindingStatus::FSTAT_MAINTENANCE_SCHEDULED) {
            slot->status = (sev == DiagnosticSeverity::DSEV_URGENT)
                               ? FindingStatus::FSTAT_INVESTIGATION_REQUIRED
                               : FindingStatus::FSTAT_ACTIVE;
            emitNotification(DiagnosticNotificationType::DNOTIF_NEW_ABNORMALITY, sev, slot->code,
                             slot->findingId, uptimeSec);
        }
    } else if (prevStatus == FindingStatus::FSTAT_DETECTED) {
        slot->status = FindingStatus::FSTAT_MONITORING;
    }

    dirtyForCheckpoint_ = true;
    return slot;
}

void PredictiveMaintenanceEngine::recordHealthyObservationForCode(DiagnosticCode code,
                                                                  uint32_t uptimeSec) {
    for (size_t i = 0U; i < app_config::DIAG_MAX_FINDINGS; ++i) {
        if (!findings_[i].inUse || findings_[i].code != code) {
            continue;
        }
        if (findings_[i].status == FindingStatus::FSTAT_ACTIVE ||
            findings_[i].status == FindingStatus::FSTAT_ACKNOWLEDGED ||
            findings_[i].status == FindingStatus::FSTAT_MONITORING ||
            findings_[i].status == FindingStatus::FSTAT_MAINTENANCE_SCHEDULED ||
            findings_[i].status == FindingStatus::FSTAT_RECURRED) {
            if (findings_[i].consecutiveHits > 0U) {
                --findings_[i].consecutiveHits;
            }
            if (findings_[i].consecutiveHits == 0U) {
                findings_[i].status          = FindingStatus::FSTAT_RESOLVED;
                findings_[i].lastObservedSec = uptimeSec;
                emitNotification(DiagnosticNotificationType::DNOTIF_IMPROVEMENT,
                                 DiagnosticSeverity::DSEV_INFORMATION, code, findings_[i].findingId,
                                 uptimeSec);
                dirtyForCheckpoint_ = true;
            }
        }
    }
}

void PredictiveMaintenanceEngine::onPumpSessionCompleted(const PumpSessionFeatureInput& in) {
    if (!cfg_.enabled) {
        return;
    }
    const uint32_t t0Us = static_cast<uint32_t>(clock_.micros());

    // Section 6: Strict eligibility filtering — NEVER contaminate baselines with simulated/bad records!
    if (in.simulated || in.calibrationInProgress || in.sensorSwitching || !in.measurementValid) {
        ++excludedSessions_;
        refreshHealthSummary();
        return;
    }

    // Track repeated runtime-limit shutdowns even if session ended abnormally
    if (in.hitRuntimeLimit) {
        ++runtimeLimitStreak_;
        if (runtimeLimitStreak_ >= cfg_.persistenceRequired) {
            upsertFinding(DiagnosticCode::DCODE_PUMP_REPEATED_RUNTIME_LIMITS,
                          DiagnosticSeverity::DSEV_WARNING, DiagnosticConfidence::DCONF_MODERATE,
                          0.0f, static_cast<float>(runtimeLimitStreak_), 100.0f, in.uptimeSec,
                          0x0004U, true);
        }
    } else {
        runtimeLimitStreak_ = 0U;
        recordHealthyObservationForCode(DiagnosticCode::DCODE_PUMP_REPEATED_RUNTIME_LIMITS,
                                        in.uptimeSec);
    }

    // Track cycling frequency & short cycles across all real non-simulated runs
    if (startWindowOriginSec_ == 0UL || (in.uptimeSec - startWindowOriginSec_) > 3600UL) {
        startWindowOriginSec_ = in.uptimeSec;
        startsInWindow_       = 1U;
    } else {
        ++startsInWindow_;
    }
    if (startsInWindow_ >= cfg_.maxStartsPerHourAdvisory) {
        upsertFinding(DiagnosticCode::DCODE_CYCLING_EXCESSIVE_FREQUENCY,
                      DiagnosticSeverity::DSEV_ADVISORY, DiagnosticConfidence::DCONF_MODERATE,
                      static_cast<float>(cfg_.maxStartsPerHourAdvisory),
                      static_cast<float>(startsInWindow_),
                      ((static_cast<float>(startsInWindow_) /
                        static_cast<float>(cfg_.maxStartsPerHourAdvisory)) -
                       1.0f) *
                          100.0f,
                      in.uptimeSec, 0x0010U, false);
    } else {
        recordHealthyObservationForCode(DiagnosticCode::DCODE_CYCLING_EXCESSIVE_FREQUENCY,
                                        in.uptimeSec);
    }

    if (in.durationSec > 0UL && in.durationSec <= cfg_.shortCycleSecThreshold && !in.interrupted &&
        !in.manualAbnormal) {
        ++shortCycleStreak_;
        if (shortCycleStreak_ >= 3U) {
            upsertFinding(DiagnosticCode::DCODE_CYCLING_REPEATED_SHORT_RUNS,
                          DiagnosticSeverity::DSEV_ADVISORY, DiagnosticConfidence::DCONF_LOW,
                          static_cast<float>(cfg_.shortCycleSecThreshold),
                          static_cast<float>(in.durationSec), -50.0f, in.uptimeSec, 0x0020U, false);
        }
    } else {
        shortCycleStreak_ = 0U;
        recordHealthyObservationForCode(DiagnosticCode::DCODE_CYCLING_REPEATED_SHORT_RUNS,
                                        in.uptimeSec);
    }

    // Exclude interrupted, incomplete, manual-abnormal, or uncalibrated sessions from pump baseline!
    if (in.interrupted || in.incomplete || in.manualAbnormal ||
        (!in.calibrated && in.sensorType != sensors::SensorType::FLOAT_SWITCH) ||
        in.durationSec == 0UL) {
        ++excludedSessions_;
        refreshHealthSummary();
        return;
    }

    // Section 8: Check comparable operating conditions; segment baselines on incompatible config!
    SessionCompatibilitySignature sig{};
    sig.sensorType          = in.sensorType;
    sig.floatMode           = in.floatMode;
    sig.tankGeometry        = in.tankGeometry;
    sig.configRevision      = in.configRevision;
    sig.calibrationRevision = in.calibrationRevision;
    sig.startThresholdPct   = in.startThresholdPct;
    sig.stopThresholdPct    = in.stopThresholdPct;
    sig.valid               = true;
    baselines_.checkOrAdoptSignature(sig);

    ++eligibleSessions_;
    primarySensor_     = in.sensorType;
    primaryCalibrated_ = in.calibrated;
    activeConfigRev_   = in.configRevision;

    // Normalize duration by observed level span when continuous levels exist (prevents false alarms
    // when manual/different starting levels produce shorter or longer sessions!)
    float effectiveDurationSec = static_cast<float>(in.durationSec);
    bool  rateValid            = false;
    float observedNetRateLpm   = 0.0f;

    if (in.sensorType != sensors::SensorType::FLOAT_SWITCH && in.hasLevels) {
        const float deltaPct = in.endLevelPct - in.startLevelPct;
        const float nominalSpan =
            (in.stopThresholdPct > in.startThresholdPct) ? (in.stopThresholdPct - in.startThresholdPct) : 60.0f;
        if (deltaPct >= 10.0f) {
            effectiveDurationSec = static_cast<float>(in.durationSec) * (nominalSpan / deltaPct);
        } else if (in.durationSec >= 90UL && deltaPct < 2.0f) {
            // Section 15: Abnormal filling progress / suspected water delivery failure (NOT confirmed dry-run!)
            upsertFinding(DiagnosticCode::DCODE_PUMP_ABNORMAL_FILL_PROGRESS,
                          DiagnosticSeverity::DSEV_WARNING, DiagnosticConfidence::DCONF_MODERATE,
                          10.0f, deltaPct, -90.0f, in.uptimeSec, 0x0008U, true);
            refreshHealthSummary();
            return;
        }
    }

    if (in.hasVolume && in.volumeAddedLiters > 1.0f && in.durationSec >= 10UL) {
        observedNetRateLpm = in.volumeAddedLiters / (static_cast<float>(in.durationSec) / 60.0f);
        rateValid          = true;
    }

    const auto readiness = baselines_.evaluatePumpReadiness(in.uptimeSec, in.calibrated);
    float      durZ      = 0.0f;
    float      durDevPct = 0.0f;
    const bool durAnom   = baselines_.fillDuration().observe(effectiveDurationSec, in.uptimeSec,
                                                             durZ, durDevPct);

    float      rateZ      = 0.0f;
    float      rateDevPct = 0.0f;
    bool       rateAnom   = false;
    if (rateValid) {
        rateAnom = baselines_.netFillRate().observe(observedNetRateLpm, in.uptimeSec, rateZ,
                                                    rateDevPct);
    }

    bool pumpAbnormalityNow = false;
    if (readiness == BaselineReadinessState::BSTATE_READY) {
        const bool slowFill = durAnom && durDevPct >= cfg_.fillDurationWarnPct;
        const bool lowRate  = rateValid && rateAnom && rateDevPct <= -cfg_.fillRateWarnDropPct;

        if (slowFill || lowRate) {
            pumpAbnormalityNow = true;
            // Section 33: Correlated evidence aggregation (grouped under one pump performance finding!)
            const DiagnosticCode code = lowRate
                                            ? DiagnosticCode::DCODE_PUMP_POSSIBLE_RESTRICTION
                                            : DiagnosticCode::DCODE_PUMP_FILL_DURATION_INCREASING;
            const uint16_t evMask = (slowFill ? 0x0001U : 0U) | (lowRate ? 0x0002U : 0U);
            const DiagnosticSeverity sev =
                (durDevPct >= 50.0f || rateDevPct <= -40.0f) ? DiagnosticSeverity::DSEV_WARNING
                                                             : DiagnosticSeverity::DSEV_ADVISORY;
            const auto conf = computeConfidence(readiness, 2U, in.calibrated, evMask);
            upsertFinding(code, sev, conf,
                          lowRate ? static_cast<float>(baselines_.netFillRate().longMean)
                                  : static_cast<float>(baselines_.fillDuration().longMean),
                          lowRate ? observedNetRateLpm : effectiveDurationSec,
                          lowRate ? rateDevPct : durDevPct, in.uptimeSec, evMask, false);
        } else {
            recordHealthyObservationForCode(DiagnosticCode::DCODE_PUMP_FILL_DURATION_INCREASING,
                                            in.uptimeSec);
            recordHealthyObservationForCode(DiagnosticCode::DCODE_PUMP_POSSIBLE_RESTRICTION,
                                            in.uptimeSec);
            recordHealthyObservationForCode(DiagnosticCode::DCODE_PUMP_ABNORMAL_FILL_PROGRESS,
                                            in.uptimeSec);
        }
    }

    if (scheduler_.isPostMaintenanceVerificationPending()) {
        if (scheduler_.evaluatePostMaintenanceProgress(pumpAbnormalityNow)) {
            emitNotification(DiagnosticNotificationType::DNOTIF_IMPROVEMENT,
                             DiagnosticSeverity::DSEV_INFORMATION,
                             DiagnosticCode::DCODE_PUMP_FILL_DURATION_INCREASING, 0UL, in.uptimeSec);
        }
    }

    if (lastPumpStartUptimeSec_ > 0UL && in.uptimeSec > lastPumpStartUptimeSec_) {
        float igZ = 0.0f, igDev = 0.0f;
        baselines_.startIntervalSec().observe(
            static_cast<float>(in.uptimeSec - lastPumpStartUptimeSec_), in.uptimeSec, igZ, igDev);
    }
    lastPumpStartUptimeSec_ = in.uptimeSec;

    refreshHealthSummary();
    lastProcessDurationUs_ = static_cast<uint32_t>(clock_.micros()) - t0Us;
}

void PredictiveMaintenanceEngine::onDepletionObserved(const DepletionFeatureInput& in) {
    if (!cfg_.enabled || in.simulated || !in.measurementValid || in.pumpCommandedOn ||
        in.netDepletionLph < 0.0f) {
        return;
    }
    if (!in.calibrated && in.sensorType != sensors::SensorType::FLOAT_SWITCH) {
        return;
    }
    wallClockSynced_ = in.wallClockSynced;
    const auto readiness = baselines_.evaluateDepletionReadiness(in.uptimeSec, in.calibrated);

    // Compare against time-of-day baseline when valid wall-clock & bucket exist (prevents false
    // leakage alerts during normal high-usage morning/evening hours!)
    float referenceLph = static_cast<float>(baselines_.depletionRate().longMean);
    if (in.wallClockSynced && baselines_.todDepletion().hasBaseline(in.hourOfDay)) {
        const float todRef = baselines_.todDepletion().getBaseline(in.hourOfDay);
        if (todRef > referenceLph) {
            referenceLph = todRef;
        }
    }

    float z = 0.0f, relDev = 0.0f;
    baselines_.depletionRate().observe(in.netDepletionLph, in.uptimeSec, z, relDev);
    if (in.wallClockSynced) {
        baselines_.todDepletion().observe(in.hourOfDay, in.netDepletionLph);
    }

    if (readiness == BaselineReadinessState::BSTATE_READY && referenceLph > 0.1f) {
        const float ratio = in.netDepletionLph / referenceLph;
        if (ratio >= cfg_.depletionWarnMultiplier && in.observationSec >= 600UL) {
            const float devPct = (ratio - 1.0f) * 100.0f;
            const auto  sev    = (ratio >= 3.5f) ? DiagnosticSeverity::DSEV_WARNING
                                                 : DiagnosticSeverity::DSEV_ADVISORY;
            upsertFinding(DiagnosticCode::DCODE_DEPLETION_ABNORMAL_PERSISTENT, sev,
                          computeConfidence(readiness, 2U, in.calibrated, 0x0040U), referenceLph,
                          in.netDepletionLph, devPct, in.uptimeSec, 0x0040U, false);
        } else {
            recordHealthyObservationForCode(DiagnosticCode::DCODE_DEPLETION_ABNORMAL_PERSISTENT,
                                            in.uptimeSec);
        }
    }
    refreshHealthSummary();
}

void PredictiveMaintenanceEngine::onSensorObservation(const SensorDiagnosticInput& in) {
    if (!cfg_.enabled || in.simulated) {
        return;
    }
    primarySensor_     = in.primarySensor;
    secondarySensor_   = in.secondarySensor;
    primaryCalibrated_ = in.calibrated;

    // 1. Float switch binary instability (never fabricates %!)
    if (in.primarySensor == sensors::SensorType::FLOAT_SWITCH) {
        if (in.floatTransitionsDelta >= 4U) {
            ++floatInstabilityStreak_;
            if (floatInstabilityStreak_ >= cfg_.persistenceRequired) {
                upsertFinding(DiagnosticCode::DCODE_SENSOR_FLOAT_INSTABILITY,
                              DiagnosticSeverity::DSEV_WARNING, DiagnosticConfidence::DCONF_MODERATE,
                              1.0f, static_cast<float>(in.floatTransitionsDelta), 300.0f,
                              in.uptimeSec, 0x0100U, false);
            }
        } else {
            floatInstabilityStreak_ = 0U;
            recordHealthyObservationForCode(DiagnosticCode::DCODE_SENSOR_FLOAT_INSTABILITY,
                                            in.uptimeSec);
        }
    }

    // 2. Resistive reed probe: tolerates normal discrete steps; flags sustained oscillation/noise!
    if (in.primarySensor == sensors::SensorType::RESISTIVE_REED) {
        if (in.reedStepOscillationsDelta >= 5U || in.noiseStdDev > 8.0f) {
            ++reedNoiseStreak_;
            if (reedNoiseStreak_ >= cfg_.persistenceRequired) {
                upsertFinding(DiagnosticCode::DCODE_SENSOR_REED_NOISE_OR_OSCILL,
                              DiagnosticSeverity::DSEV_ADVISORY, DiagnosticConfidence::DCONF_MODERATE,
                              2.0f, in.noiseStdDev, 200.0f, in.uptimeSec, 0x0200U, false);
            }
        } else {
            reedNoiseStreak_ = 0U;
            recordHealthyObservationForCode(DiagnosticCode::DCODE_SENSOR_REED_NOISE_OR_OSCILL,
                                            in.uptimeSec);
        }
    }

    // 3. Pressure HX710B: timeout frequency + noise/drift (NEVER auto-recalibrates!)
    if (in.primarySensor == sensors::SensorType::PRESSURE_HX710) {
        if (in.timeoutCountDelta >= 3U) {
            ++pressureTimeoutStreak_;
            if (pressureTimeoutStreak_ >= cfg_.persistenceRequired) {
                upsertFinding(DiagnosticCode::DCODE_SENSOR_PRESSURE_TIMEOUTS,
                              DiagnosticSeverity::DSEV_WARNING, DiagnosticConfidence::DCONF_HIGH,
                              0.0f, static_cast<float>(in.timeoutCountDelta), 100.0f, in.uptimeSec,
                              0x0400U, true);
            }
        } else {
            pressureTimeoutStreak_ = 0U;
            recordHealthyObservationForCode(DiagnosticCode::DCODE_SENSOR_PRESSURE_TIMEOUTS,
                                            in.uptimeSec);
        }

        float nZ = 0.0f, nDev = 0.0f;
        baselines_.sensorNoise().observe(in.noiseStdDev, in.uptimeSec, nZ, nDev);
        if (fabsf(in.zeroOffsetDriftPct) >= 6.0f || in.noiseStdDev >= 5.0f) {
            ++pressureDriftStreak_;
            if (pressureDriftStreak_ >= cfg_.persistenceRequired) {
                upsertFinding(DiagnosticCode::DCODE_SENSOR_PRESSURE_DRIFT_OR_NOISE,
                              DiagnosticSeverity::DSEV_ADVISORY, DiagnosticConfidence::DCONF_MODERATE,
                              0.0f, fabsf(in.zeroOffsetDriftPct) >= 6.0f ? in.zeroOffsetDriftPct : in.noiseStdDev,
                              100.0f, in.uptimeSec, 0x0800U, false);
            }
        } else {
            pressureDriftStreak_ = 0U;
            recordHealthyObservationForCode(DiagnosticCode::DCODE_SENSOR_PRESSURE_DRIFT_OR_NOISE,
                                            in.uptimeSec);
        }
    }

    // 4. Evidence-based stuck sensor detection (Section 23):
    // Unchanged reading while pump OFF is normal; only suspected stuck when pump is ON & expected movement absent!
    if (in.pumpCommandedOn && in.pumpRunSec >= 120UL && in.measurementUnchangedDuringFill &&
        in.primaryValid) {
        ++stuckObservationStreak_;
        if (stuckObservationStreak_ >= cfg_.persistenceRequired) {
            upsertFinding(DiagnosticCode::DCODE_SENSOR_SUSPECTED_STUCK,
                          DiagnosticSeverity::DSEV_WARNING, DiagnosticConfidence::DCONF_MODERATE,
                          1.0f, 0.0f, -100.0f, in.uptimeSec, 0x1000U, true);
        }
    } else {
        stuckObservationStreak_ = 0U;
        recordHealthyObservationForCode(DiagnosticCode::DCODE_SENSOR_SUSPECTED_STUCK, in.uptimeSec);
    }

    // 5. Secondary sensor disagreement analysis (Section 24 — accounts for combined uncertainty!)
    if (in.secondarySensor != sensors::SensorType::NONE && in.primaryValid && in.secondaryValid &&
        in.primarySensor != sensors::SensorType::FLOAT_SWITCH &&
        in.secondarySensor != sensors::SensorType::FLOAT_SWITCH) {
        const float diff = fabsf(in.primaryLevelPct - in.secondaryLevelPct);
        const float tol  = in.primaryUncertaintyPct + in.secondaryUncertaintyPct + 8.0f;
        if (diff > tol) {
            ++disagreementStreak_;
            if (disagreementStreak_ >= cfg_.persistenceRequired) {
                upsertFinding(DiagnosticCode::DCODE_SENSOR_SECONDARY_DISAGREEMENT,
                              DiagnosticSeverity::DSEV_WARNING, DiagnosticConfidence::DCONF_MODERATE,
                              tol, diff, ((diff / tol) - 1.0f) * 100.0f, in.uptimeSec, 0x2000U,
                              false);
            }
        } else {
            disagreementStreak_ = 0U;
            recordHealthyObservationForCode(DiagnosticCode::DCODE_SENSOR_SECONDARY_DISAGREEMENT,
                                            in.uptimeSec);
        }
    }

    refreshHealthSummary();
}

void PredictiveMaintenanceEngine::onPredictionEvaluated(bool directGroundTruthValid,
                                                        float predictedDurationSec,
                                                        float actualDurationSec,
                                                        uint32_t modelRevision,
                                                        uint32_t uptimeSec) {
    // Section 27: NEVER validate a prediction model using estimated measurements as ground truth!
    if (!cfg_.enabled || !directGroundTruthValid || actualDurationSec <= 0.0f ||
        predictedDurationSec <= 0.0f) {
        return;
    }
    activeModelRev_       = modelRevision;
    const float absErrSec = fabsf(predictedDurationSec - actualDurationSec);
    float       z = 0.0f, relDev = 0.0f;
    const bool  anom = baselines_.predictionAbsErrSec().observe(absErrSec, uptimeSec, z, relDev);
    if (baselines_.predictionAbsErrSec().count >= app_config::DIAG_MIN_LEARNING_SESSIONS && anom &&
        absErrSec > (actualDurationSec * 0.25f)) {
        upsertFinding(DiagnosticCode::DCODE_PREDICTION_ERROR_INCREASING,
                      DiagnosticSeverity::DSEV_ADVISORY, DiagnosticConfidence::DCONF_LOW,
                      static_cast<float>(baselines_.predictionAbsErrSec().longMean), absErrSec,
                      relDev, uptimeSec, 0x4000U, false);
    } else {
        recordHealthyObservationForCode(DiagnosticCode::DCODE_PREDICTION_ERROR_INCREASING,
                                        uptimeSec);
    }
    refreshHealthSummary();
}

void PredictiveMaintenanceEngine::onControllerHealthObserved(const ControllerReliabilityInput& in) {
    if (!cfg_.enabled) {
        return;
    }
    const uint32_t severeEvents =
        in.watchdogResetCount + in.allocationFailureCount + in.missedControlDeadlines;
    const uint32_t totalInstab =
        severeEvents + in.unexpectedResetCount + in.storageErrorCount;
    if (severeEvents >= 2UL || totalInstab >= 5UL) {
        upsertFinding(DiagnosticCode::DCODE_CONTROLLER_INSTABILITY,
                      severeEvents >= 2UL ? DiagnosticSeverity::DSEV_WARNING
                                          : DiagnosticSeverity::DSEV_ADVISORY,
                      DiagnosticConfidence::DCONF_HIGH, 0.0f, static_cast<float>(totalInstab),
                      100.0f, in.uptimeSec, 0x8000U, false);
    } else {
        recordHealthyObservationForCode(DiagnosticCode::DCODE_CONTROLLER_INSTABILITY, in.uptimeSec);
    }
    refreshHealthSummary();
}

void PredictiveMaintenanceEngine::onConfigurationChanged(sensors::SensorType primary,
                                                         sensors::SensorType secondary,
                                                         bool calibrated, uint32_t configRevision,
                                                         uint32_t calibrationRevision,
                                                         bool pumpReplaced) {
    const bool sensorChanged = (primary != primarySensor_);
    primarySensor_           = primary;
    secondarySensor_         = secondary;
    primaryCalibrated_       = calibrated;
    activeConfigRev_         = configRevision;

    // Section 55: Selectively invalidate only affected baselines (preserve compatible history!)
    if (pumpReplaced) {
        baselines_.invalidatePumpBaselines();
        for (size_t i = 0U; i < app_config::DIAG_MAX_FINDINGS; ++i) {
            if (findings_[i].inUse &&
                findings_[i].category == DiagnosticCategory::DCAT_PUMP_PERFORMANCE) {
                findings_[i].status = FindingStatus::FSTAT_INVALIDATED;
            }
        }
    }
    if (sensorChanged || calibrationRevision != baselines_.getSignature().calibrationRevision) {
        baselines_.invalidateSensorBaselines();
        if (sensorChanged) {
            baselines_.invalidatePumpBaselines();
        }
    }
    refreshHealthSummary();
}

void PredictiveMaintenanceEngine::tick(uint32_t totalRuntimeHours, uint32_t totalStartCount,
                                       bool wallClockSynced, uint64_t nowEpochSec,
                                       uint32_t activeModelRevision) {
    if (!cfg_.enabled) {
        return;
    }
    // Section 45: Respect ResourceManager pressure (defer non-essential work under HIGH/CRITICAL!)
    if (resourceManager_ &&
        (resourceManager_->getPressureState() == resources::ResourcePressureState::PRESSURE_HIGH ||
         resourceManager_->getPressureState() ==
             resources::ResourcePressureState::PRESSURE_CRITICAL)) {
        resourceDeferred_ = true;
        refreshHealthSummary();
        return;
    }
    resourceDeferred_ = false;
    wallClockSynced_  = wallClockSynced;

    // Reuse Phase 7 PredictionEngine model revision if provided (zero duplication!)
    if (activeModelRevision != 0UL) {
        activeModelRev_ = activeModelRevision;
    }

    uint8_t pumpFindings   = 0U;
    uint8_t sensorFindings = 0U;
    for (size_t i = 0U; i < app_config::DIAG_MAX_FINDINGS; ++i) {
        if (!findings_[i].inUse) {
            continue;
        }
        if (findings_[i].status == FindingStatus::FSTAT_ACTIVE ||
            findings_[i].status == FindingStatus::FSTAT_INVESTIGATION_REQUIRED ||
            findings_[i].status == FindingStatus::FSTAT_RECURRED) {
            if (findings_[i].category == DiagnosticCategory::DCAT_PUMP_PERFORMANCE) {
                ++pumpFindings;
            } else if (findings_[i].category == DiagnosticCategory::DCAT_SENSOR_HEALTH) {
                ++sensorFindings;
            }
        }
    }

    const uint8_t newlyDue =
        scheduler_.evaluate(totalRuntimeHours, totalStartCount, wallClockSynced, nowEpochSec,
                            pumpFindings, sensorFindings);
    if (newlyDue > 0U) {
        const uint32_t nowSec = static_cast<uint32_t>(clock_.millis() / 1000UL);
        emitNotification(scheduler_.getOverdueCount() > 0U
                             ? DiagnosticNotificationType::DNOTIF_MAINTENANCE_OVERDUE
                             : DiagnosticNotificationType::DNOTIF_MAINTENANCE_DUE,
                         DiagnosticSeverity::DSEV_ADVISORY,
                         DiagnosticCode::DCODE_MAINTENANCE_INTERVAL_DUE, 0UL, nowSec);
    }

    // Section 42: Batched periodic checkpointing to protect flash endurance
    const uint32_t nowMs = static_cast<uint32_t>(clock_.millis());
    if (dirtyForCheckpoint_ && kvStore_ &&
        (nowMs - lastCheckpointMs_) >= app_config::DIAG_CHECKPOINT_INTERVAL_MS) {
        if (scheduler_.persistSummary(kvStore_)) {
            dirtyForCheckpoint_ = false;
            lastCheckpointMs_   = nowMs;
        }
    }

    refreshHealthSummary();
}

bool PredictiveMaintenanceEngine::acknowledgeFinding(uint32_t findingId) {
    for (size_t i = 0U; i < app_config::DIAG_MAX_FINDINGS; ++i) {
        if (findings_[i].inUse && findings_[i].findingId == findingId) {
            // Section 32: Acknowledging NEVER resolves or clears an active underlying abnormality!
            if (findings_[i].status == FindingStatus::FSTAT_ACTIVE ||
                findings_[i].status == FindingStatus::FSTAT_INVESTIGATION_REQUIRED ||
                findings_[i].status == FindingStatus::FSTAT_RECURRED) {
                findings_[i].status = FindingStatus::FSTAT_ACKNOWLEDGED;
                dirtyForCheckpoint_ = true;
                refreshHealthSummary();
                return true;
            }
        }
    }
    return false;
}

bool PredictiveMaintenanceEngine::recordMaintenance(
    MaintenanceCategory category, uint32_t operatingHours, uint32_t startCount,
    bool wallClockSynced, uint64_t epochSec, uint32_t relatedFindingId, uint32_t configRevision,
    const char* technicianId, const char* notes, uint32_t& outRecordId) {
    const uint32_t nowSec = static_cast<uint32_t>(clock_.millis() / 1000UL);
    if (!scheduler_.recordMaintenance(category, operatingHours, startCount, nowSec, wallClockSynced,
                                      epochSec, relatedFindingId, configRevision, technicianId,
                                      notes, outRecordId)) {
        return false;
    }

    // Section 36: Post-maintenance baseline segmentation without auto-declaring healthy!
    if (category == MaintenanceCategory::MAINT_PUMP_SERVICING ||
        category == MaintenanceCategory::MAINT_PIPE_INSPECTION) {
        baselines_.invalidatePumpBaselines();
    } else if (category == MaintenanceCategory::MAINT_SENSOR_INSPECTION ||
               category == MaintenanceCategory::MAINT_CALIBRATION_REVIEW) {
        baselines_.invalidateSensorBaselines();
    }

    if (relatedFindingId != 0UL) {
        for (size_t i = 0U; i < app_config::DIAG_MAX_FINDINGS; ++i) {
            if (findings_[i].inUse && findings_[i].findingId == relatedFindingId &&
                findings_[i].status != FindingStatus::FSTAT_RESOLVED) {
                findings_[i].status = FindingStatus::FSTAT_MAINTENANCE_SCHEDULED;
            }
        }
    }

    dirtyForCheckpoint_ = true;
    scheduler_.persistSummary(kvStore_);
    refreshHealthSummary();
    return true;
}

DiagnosticCapabilityProfile PredictiveMaintenanceEngine::getCapabilities() const {
    DiagnosticCapabilityProfile c{};
    const uint32_t nowSec = static_cast<uint32_t>(clock_.millis() / 1000UL);
    const auto     pReady = baselines_.evaluatePumpReadiness(nowSec, primaryCalibrated_);
    const auto     dReady = baselines_.evaluateDepletionReadiness(nowSec, primaryCalibrated_);

    if (!cfg_.enabled) {
        c.pumpPerformanceMonitoring    = CapabilitySupportState::CAP_DISABLED;
        c.abnormalDepletionAnalysis    = CapabilitySupportState::CAP_DISABLED;
        c.excessiveCyclingDetection    = CapabilitySupportState::CAP_DISABLED;
        c.sensorDegradationDiagnostics = CapabilitySupportState::CAP_DISABLED;
        c.secondarySensorCrossCheck    = CapabilitySupportState::CAP_DISABLED;
        c.timeOfDayPatternAnalysis     = CapabilitySupportState::CAP_DISABLED;
        c.predictionResidualAnalysis   = CapabilitySupportState::CAP_DISABLED;
    } else {
        c.pumpPerformanceMonitoring =
            (pReady == BaselineReadinessState::BSTATE_READY)
                ? CapabilitySupportState::CAP_SUPPORTED
                : ((!primaryCalibrated_ && primarySensor_ != sensors::SensorType::FLOAT_SWITCH)
                       ? CapabilitySupportState::CAP_CALIBRATION_REQUIRED
                       : CapabilitySupportState::CAP_INSUFFICIENT_DATA);
        c.abnormalDepletionAnalysis =
            (primarySensor_ == sensors::SensorType::FLOAT_SWITCH)
                ? CapabilitySupportState::CAP_PARTIALLY_SUPPORTED
                : ((dReady == BaselineReadinessState::BSTATE_READY)
                       ? CapabilitySupportState::CAP_SUPPORTED
                       : CapabilitySupportState::CAP_INSUFFICIENT_DATA);
        c.excessiveCyclingDetection    = CapabilitySupportState::CAP_SUPPORTED;
        c.sensorDegradationDiagnostics = CapabilitySupportState::CAP_SUPPORTED;
        c.secondarySensorCrossCheck    = (secondarySensor_ != sensors::SensorType::NONE)
                                             ? CapabilitySupportState::CAP_SUPPORTED
                                             : CapabilitySupportState::CAP_NOT_SUPPORTED;
        c.timeOfDayPatternAnalysis     = wallClockSynced_
                                             ? CapabilitySupportState::CAP_SUPPORTED
                                             : CapabilitySupportState::CAP_INSUFFICIENT_DATA;
        c.predictionResidualAnalysis   = CapabilitySupportState::CAP_SUPPORTED;
    }

    // Section 4 & 26: Explicitly NOT_SUPPORTED on TankView V2 PCB unless optional extension reports present!
    c.motorCurrentMonitoring     = (elecExt_ && elecExt_->isMotorCurrentAvailable())
                                       ? CapabilitySupportState::CAP_SUPPORTED
                                       : CapabilitySupportState::CAP_NOT_SUPPORTED;
    c.supplyVoltageMonitoring    = (elecExt_ && elecExt_->isSupplyVoltageAvailable())
                                       ? CapabilitySupportState::CAP_SUPPORTED
                                       : CapabilitySupportState::CAP_NOT_SUPPORTED;
    c.electricalPowerMonitoring  = (elecExt_ && elecExt_->isMotorCurrentAvailable() &&
                                    elecExt_->isSupplyVoltageAvailable())
                                       ? CapabilitySupportState::CAP_SUPPORTED
                                       : CapabilitySupportState::CAP_NOT_SUPPORTED;
    c.flowMeterVerification      = (elecExt_ && elecExt_->isFlowMeterAvailable())
                                       ? CapabilitySupportState::CAP_SUPPORTED
                                       : CapabilitySupportState::CAP_NOT_SUPPORTED;
    c.motorTemperatureMonitoring = (elecExt_ && elecExt_->isMotorTemperatureAvailable())
                                       ? CapabilitySupportState::CAP_SUPPORTED
                                       : CapabilitySupportState::CAP_NOT_SUPPORTED;
    c.vibrationMonitoring        = (elecExt_ && elecExt_->isVibrationAvailable())
                                       ? CapabilitySupportState::CAP_SUPPORTED
                                       : CapabilitySupportState::CAP_NOT_SUPPORTED;
    c.contactorAuxiliaryFeedback = (elecExt_ && elecExt_->isContactorFeedbackAvailable())
                                       ? CapabilitySupportState::CAP_SUPPORTED
                                       : CapabilitySupportState::CAP_NOT_SUPPORTED;
    c.independentDryRunHardware  = CapabilitySupportState::CAP_NOT_SUPPORTED;
    c.sourceWaterSensing         = (elecExt_ && elecExt_->isSourceWaterSensorAvailable())
                                       ? CapabilitySupportState::CAP_SUPPORTED
                                       : CapabilitySupportState::CAP_NOT_SUPPORTED;
    return c;
}

void PredictiveMaintenanceEngine::refreshHealthSummary() {
    const uint32_t nowSec = static_cast<uint32_t>(clock_.millis() / 1000UL);
    DiagnosticStatusSnapshot s{};
    s.pumpBaselineReadiness      = baselines_.evaluatePumpReadiness(nowSec, primaryCalibrated_);
    s.depletionBaselineReadiness = baselines_.evaluateDepletionReadiness(nowSec, primaryCalibrated_);
    s.fillDurationTrend          = baselines_.fillDuration().evaluateTrend(2.0f, false);
    s.fillRateTrend              = baselines_.netFillRate().evaluateTrend(0.15f, true);
    s.depletionTrend             = baselines_.depletionRate().evaluateTrend(0.15f, false);
    s.cyclingTrend               = baselines_.startIntervalSec().evaluateTrend(15.0f, true);

    s.eligibleSessionsCount   = eligibleSessions_;
    s.excludedSessionsCount   = excludedSessions_;
    s.baselineFillDurationSec = static_cast<float>(baselines_.fillDuration().longMean);
    s.recentFillDurationSec   = baselines_.fillDuration().shortEwma;
    if (s.baselineFillDurationSec > 0.1f) {
        s.fillDurationDeviationPct =
            ((s.recentFillDurationSec - s.baselineFillDurationSec) / s.baselineFillDurationSec) *
            100.0f;
    }
    s.baselineNetFillRateLpm = static_cast<float>(baselines_.netFillRate().longMean);
    s.recentNetFillRateLpm   = baselines_.netFillRate().shortEwma;
    if (s.baselineNetFillRateLpm > 0.01f) {
        s.netFillRateDeviationPct =
            ((s.recentNetFillRateLpm - s.baselineNetFillRateLpm) / s.baselineNetFillRateLpm) *
            100.0f;
    }
    s.baselineDepletionLph     = static_cast<float>(baselines_.depletionRate().longMean);
    s.recentDepletionLph       = baselines_.depletionRate().shortEwma;
    s.predictionMaeSec         = static_cast<float>(baselines_.predictionAbsErrSec().longMean);
    s.dueScheduleCount         = scheduler_.getDueCount();
    s.overdueScheduleCount     = scheduler_.getOverdueCount();
    s.resourceDeferred         = resourceDeferred_;
    s.postMaintenanceVerifying = scheduler_.isPostMaintenanceVerificationPending();

    // Cold-start honesty (Section 54): NEVER report HEALTHY when insufficient baseline data exists!
    const bool ready      = (s.pumpBaselineReadiness == BaselineReadinessState::BSTATE_READY);
    s.pumpHealth          = ready ? HealthIndicator::HIND_HEALTHY : HealthIndicator::HIND_UNKNOWN;
    s.sensorHealth        = HealthIndicator::HIND_HEALTHY;
    s.waterSystemHealth   = (s.depletionBaselineReadiness == BaselineReadinessState::BSTATE_READY)
                                ? HealthIndicator::HIND_HEALTHY
                                : HealthIndicator::HIND_UNKNOWN;
    s.controllerHealth    = HealthIndicator::HIND_HEALTHY;
    s.maintenanceHealth   = (s.overdueScheduleCount > 0U)
                                ? HealthIndicator::HIND_ATTENTION_REQUIRED
                                : ((s.dueScheduleCount > 0U) ? HealthIndicator::HIND_MONITORING
                                                             : HealthIndicator::HIND_HEALTHY);
    s.overallConfidence   = ready ? DiagnosticConfidence::DCONF_MODERATE
                                  : DiagnosticConfidence::DCONF_VERY_LOW;

    uint8_t activeFindings = 0U;
    DiagnosticFinding* topFinding = nullptr;
    for (size_t i = 0U; i < app_config::DIAG_MAX_FINDINGS; ++i) {
        if (!findings_[i].inUse) {
            continue;
        }
        const auto st = findings_[i].status;
        if (st == FindingStatus::FSTAT_ACTIVE || st == FindingStatus::FSTAT_ACKNOWLEDGED ||
            st == FindingStatus::FSTAT_INVESTIGATION_REQUIRED ||
            st == FindingStatus::FSTAT_RECURRED) {
            ++activeFindings;
            if (!topFinding ||
                static_cast<uint8_t>(findings_[i].severity) >
                    static_cast<uint8_t>(topFinding->severity)) {
                topFinding = &findings_[i];
            }
            const HealthIndicator ind =
                (findings_[i].severity >= DiagnosticSeverity::DSEV_WARNING)
                    ? HealthIndicator::HIND_INVESTIGATION_REQUIRED
                    : HealthIndicator::HIND_ATTENTION_REQUIRED;
            if (findings_[i].category == DiagnosticCategory::DCAT_PUMP_PERFORMANCE ||
                findings_[i].category == DiagnosticCategory::DCAT_PUMP_CYCLING) {
                s.pumpHealth = ind;
            } else if (findings_[i].category == DiagnosticCategory::DCAT_SENSOR_HEALTH) {
                s.sensorHealth = ind;
            } else if (findings_[i].category == DiagnosticCategory::DCAT_WATER_DEPLETION) {
                s.waterSystemHealth = ind;
            } else if (findings_[i].category == DiagnosticCategory::DCAT_CONTROLLER_RELIABILITY) {
                s.controllerHealth = ind;
            }
        }
    }
    s.activeFindingCount = activeFindings;

    if (topFinding != nullptr) {
        s.overallHealth = (topFinding->severity >= DiagnosticSeverity::DSEV_WARNING)
                              ? HealthIndicator::HIND_INVESTIGATION_REQUIRED
                              : HealthIndicator::HIND_ATTENTION_REQUIRED;
        s.overallConfidence = topFinding->confidence;
        if (topFinding->category == DiagnosticCategory::DCAT_PUMP_PERFORMANCE ||
            topFinding->category == DiagnosticCategory::DCAT_PUMP_CYCLING) {
            snprintf(s.glcdShortStatus, sizeof(s.glcdShortStatus), "PUMP CHECK ADVISED");
        } else if (topFinding->category == DiagnosticCategory::DCAT_WATER_DEPLETION) {
            snprintf(s.glcdShortStatus, sizeof(s.glcdShortStatus), "ABNORMAL DEPLETION");
        } else if (topFinding->category == DiagnosticCategory::DCAT_SENSOR_HEALTH) {
            snprintf(s.glcdShortStatus, sizeof(s.glcdShortStatus), "SENSOR CHECK ADVISED");
        } else {
            snprintf(s.glcdShortStatus, sizeof(s.glcdShortStatus), "SYSTEM ATTENTION");
        }
    } else if (s.dueScheduleCount > 0U) {
        s.overallHealth = HealthIndicator::HIND_MONITORING;
        snprintf(s.glcdShortStatus, sizeof(s.glcdShortStatus), "MAINTENANCE DUE");
    } else if (!ready) {
        s.overallHealth = HealthIndicator::HIND_UNKNOWN;
        snprintf(s.glcdShortStatus, sizeof(s.glcdShortStatus), "LEARNING PATTERNS");
    } else {
        s.overallHealth = HealthIndicator::HIND_HEALTHY;
        snprintf(s.glcdShortStatus, sizeof(s.glcdShortStatus), "SYSTEM NORMAL");
    }

    cachedStatus_ = s;
}

DiagnosticStatusSnapshot PredictiveMaintenanceEngine::getStatusSnapshot() const {
    return cachedStatus_;
}

size_t PredictiveMaintenanceEngine::getFindingCount() const {
    size_t n = 0U;
    for (size_t i = 0U; i < app_config::DIAG_MAX_FINDINGS; ++i) {
        if (findings_[i].inUse) {
            ++n;
        }
    }
    return n;
}

const DiagnosticFinding* PredictiveMaintenanceEngine::getFindingAt(size_t idx) const {
    size_t seen = 0U;
    for (size_t i = 0U; i < app_config::DIAG_MAX_FINDINGS; ++i) {
        if (!findings_[i].inUse) {
            continue;
        }
        if (seen == idx) {
            return &findings_[i];
        }
        ++seen;
    }
    return nullptr;
}

const DiagnosticFinding* PredictiveMaintenanceEngine::findFindingById(uint32_t findingId) const {
    for (size_t i = 0U; i < app_config::DIAG_MAX_FINDINGS; ++i) {
        if (findings_[i].inUse && findings_[i].findingId == findingId) {
            return &findings_[i];
        }
    }
    return nullptr;
}

bool PredictiveMaintenanceEngine::popPendingNotification(DiagnosticNotificationEvent& outEvt) {
    if (notifCount_ == 0U) {
        return false;
    }
    const size_t oldest = (notifHead_ + app_config::DIAG_MAX_NOTIFICATIONS - notifCount_) %
                          app_config::DIAG_MAX_NOTIFICATIONS;
    outEvt                       = notifications_[oldest];
    notifications_[oldest].inUse = false;
    --notifCount_;
    return true;
}

}  // namespace maintenance
}  // namespace tankview

#endif  // ENABLE_EXTENDED_DIAGNOSTICS
