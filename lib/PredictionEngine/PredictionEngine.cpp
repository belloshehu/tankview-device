#include "PredictionEngine.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace tankview {
namespace prediction {

PredictionEngine::PredictionEngine(const hal::IClock& clock,
                                   const timesvc::TimeService* timeService,
                                   const learning::LearningDataRepository* learningRepo,
                                   ModelPersistenceService* persistence)
    : clock_(clock),
      timeSvc_(timeService),
      learningRepo_(learningRepo),
      persistence_(persistence),
      cfg_(PredictionEngineConfig::createProductionDefault()),
      initialized_(false),
      dirty_(false),
      lastCheckpointMs_(0U),
      sessionCursor_(0U),
      obsCursor_(0U),
      nextRecommendationId_(1U),
      durationModel_(app_config::PRED_MIN_VALID_SESSIONS),
      rateModel_(app_config::PRED_MIN_VALID_SESSIONS),
      floatModel_(app_config::PRED_MIN_FLOAT_CYCLES),
      consumptionModel_(app_config::PRED_MIN_CONSUMPTION_OBS),
      levelEstimator_(),
      evaluator_(),
      telemetry_{},
      bundleScratch_{} {}

void PredictionEngine::init(const PredictionEngineConfig& cfg) {
    cfg_ = cfg;
    if (!cfg_.isSimulationInstance) {
        cfg_.allowSimulatedTraining = false;
    }
    durationModel_.configure(cfg_.primarySensor, cfg_.configRevision, cfg_.calibrationRevision,
                             cfg_.minValidSessions);
    rateModel_.configure(cfg_.primarySensor, cfg_.configRevision, cfg_.calibrationRevision,
                         cfg_.minValidSessions);
    floatModel_.configure(cfg_.floatMode, cfg_.hasFloatSpanVolume, cfg_.floatSpanLiters,
                          cfg_.configRevision, cfg_.calibrationRevision, cfg_.minValidSessions);
    consumptionModel_.configure(cfg_.primarySensor, cfg_.configRevision, cfg_.calibrationRevision,
                                app_config::PRED_MIN_CONSUMPTION_OBS);
    levelEstimator_.reset();
    sessionCursor_   = 0U;
    obsCursor_       = 0U;
    initialized_     = true;
    lastCheckpointMs_ = clock_.millis();

    telemetry_                                     = PredictionTelemetrySnapshot{};
    telemetry_.engineInitialized                   = true;
    telemetry_.predictivePhysicalActivationAllowed = false;
    telemetry_.activeSensorType                    = cfg_.primarySensor;
    telemetry_.configRevision                      = cfg_.configRevision;
    telemetry_.calibrationRevision                 = cfg_.calibrationRevision;
    telemetry_.minRequiredSamples                  = cfg_.minValidSessions;
    telemetry_.overallState                        = ModelState::COLLECTING_DATA;
    telemetry_.levelSource                         = EstimationSource::UNKNOWN;
    telemetry_.unavailableReason = PredictionUnavailableReason::COLD_START_INSUFFICIENT_DATA;
    telemetry_.predictiveRejectionReason =
        safety::PredictiveRejectionReason::PREDICTIVE_MODE_DISABLED;
}

void PredictionEngine::reconfigure(const PredictionEngineConfig& cfg) {
    const bool tankChanged = (cfg.tankCapacityLiters != cfg_.tankCapacityLiters ||
                              cfg.tankGeometryValid != cfg_.tankGeometryValid);
    const bool sensorChanged = (cfg.primarySensor != cfg_.primarySensor);
    const bool calChanged    = (cfg.calibrationRevision != cfg_.calibrationRevision);
    const bool floatChanged  = (cfg.floatMode != cfg_.floatMode);

    cfg_ = cfg;
    if (!cfg_.isSimulationInstance) {
        cfg_.allowSimulatedTraining = false;
    }

    durationModel_.configure(cfg_.primarySensor, cfg_.configRevision, cfg_.calibrationRevision,
                             cfg_.minValidSessions);
    rateModel_.configure(cfg_.primarySensor, cfg_.configRevision, cfg_.calibrationRevision,
                         cfg_.minValidSessions);
    floatModel_.configure(cfg_.floatMode, cfg_.hasFloatSpanVolume, cfg_.floatSpanLiters,
                          cfg_.configRevision, cfg_.calibrationRevision, cfg_.minValidSessions);
    consumptionModel_.configure(cfg_.primarySensor, cfg_.configRevision, cfg_.calibrationRevision,
                                app_config::PRED_MIN_CONSUMPTION_OBS);

    if (tankChanged || sensorChanged || calChanged || floatChanged) {
        if (tankChanged) {
            durationModel_.invalidate(ModelInvalidationReason::TANK_CONFIG_CHANGED);
            rateModel_.invalidate(ModelInvalidationReason::TANK_CONFIG_CHANGED);
            consumptionModel_.invalidate(ModelInvalidationReason::TANK_CONFIG_CHANGED);
        }
        levelEstimator_.reset();
        evaluator_.reset();
        sessionCursor_ = 0U;
        obsCursor_     = 0U;
        dirty_         = true;
    }
}

ModelLoadReport PredictionEngine::loadPersistedModels() {
    ModelLoadReport rep{};
    if (persistence_ == nullptr) {
        rep.status = storage::StorageResult::NOT_INITIALIZED;
        return rep;
    }

    memset(&bundleScratch_, 0, sizeof(bundleScratch_));
    rep = persistence_->loadBundle(bundleScratch_, cfg_.configRevision, cfg_.calibrationRevision,
                                   cfg_.primarySensor);
    if (!rep.loaded) {
        if (rep.corrupted) {
            durationModel_.invalidate(ModelInvalidationReason::CORRUPTED_PERSISTENCE);
        } else if (rep.schemaMismatch) {
            durationModel_.invalidate(ModelInvalidationReason::SCHEMA_MISMATCH);
        } else if (rep.incompatibleConfig) {
            durationModel_.invalidate(ModelInvalidationReason::TANK_CONFIG_CHANGED);
            rateModel_.invalidate(ModelInvalidationReason::TANK_CONFIG_CHANGED);
            floatModel_.invalidate(ModelInvalidationReason::TANK_CONFIG_CHANGED);
            consumptionModel_.invalidate(ModelInvalidationReason::TANK_CONFIG_CHANGED);
        }
        levelEstimator_.invalidateAfterPowerOutage();
        return rep;
    }

    durationModel_.restoreFromPersistence(bundleScratch_.durationMeta,
                                          bundleScratch_.durationGlobal,
                                          bundleScratch_.durationGroups,
                                          FillingDurationModel::kMaxGroups);
    rateModel_.restoreFromPersistence(bundleScratch_.rateMeta, bundleScratch_.rateNom,
                                      bundleScratch_.rateLow, bundleScratch_.rateHigh);
    floatModel_.restoreFromPersistence(bundleScratch_.floatMeta, bundleScratch_.floatMode,
                                       bundleScratch_.hasFloatSpanVol,
                                       bundleScratch_.floatSpanLiters, bundleScratch_.floatFill,
                                       bundleScratch_.floatDepl);
    consumptionModel_.restoreFromPersistence(bundleScratch_.consMeta, bundleScratch_.consLph,
                                             bundleScratch_.consPct, bundleScratch_.consBuckets);
    evaluator_.restore(bundleScratch_.durErr, bundleScratch_.lvlErr, bundleScratch_.volErr);

    // Section 28: NEVER restore an old water-level estimate as a current trusted measurement!
    levelEstimator_.invalidateAfterPowerOutage();
    dirty_ = false;
    return rep;
}

ModelBundleState PredictionEngine::exportBundle() const {
    ModelBundleState b{};
    b.savedBootId         = (timeSvc_ != nullptr) ? timeSvc_->getBootId() : 0U;
    b.configRevision      = cfg_.configRevision;
    b.calibrationRevision = cfg_.calibrationRevision;
    b.sensorType          = cfg_.primarySensor;
    b.floatMode           = cfg_.floatMode;
    b.hasFloatSpanVol     = cfg_.hasFloatSpanVolume;
    b.floatSpanLiters     = cfg_.floatSpanLiters;

    b.durationMeta   = durationModel_.getMetadata();
    b.durationGlobal = durationModel_.getGlobalStats();
    for (size_t i = 0U; i < FillingDurationModel::kMaxGroups; ++i) {
        b.durationGroups[i] = durationModel_.getGroupStats(i);
    }

    b.rateMeta = rateModel_.getMetadata();
    b.rateNom  = rateModel_.getNominalStats();
    b.rateLow  = rateModel_.getLowerStats();
    b.rateHigh = rateModel_.getUpperStats();

    b.floatMeta = floatModel_.getMetadata();
    b.floatFill = floatModel_.getFillDurationStats();
    b.floatDepl = floatModel_.getDepletionIntervalStats();

    b.consMeta = consumptionModel_.getMetadata();
    b.consLph  = consumptionModel_.getGeneralLphStats();
    b.consPct  = consumptionModel_.getGeneralPctPerHourStats();
    for (size_t d = 0U; d < ConsumptionModel::kDayTypes; ++d) {
        for (size_t h = 0U; h < ConsumptionModel::kHoursPerDay; ++h) {
            b.consBuckets[d][h] = consumptionModel_.getBucket(static_cast<uint8_t>(d),
                                                              static_cast<uint8_t>(h));
        }
    }

    b.durErr = evaluator_.getDurationAcc();
    b.lvlErr = evaluator_.getLevelAcc();
    b.volErr = evaluator_.getVolumeAcc();
    return b;
}

storage::StorageResult PredictionEngine::persistModelsIfDirty(bool force) {
    if (persistence_ == nullptr) {
        return storage::StorageResult::NOT_INITIALIZED;
    }
    const hal::TimeMs nowMs = clock_.millis();
    if (!force) {
        if (!dirty_) {
            return storage::StorageResult::SUCCESS;
        }
        if ((nowMs - lastCheckpointMs_) < (app_config::PRED_MODEL_CHECKPOINT_SEC * 1000UL)) {
            return storage::StorageResult::BUSY;
        }
    }
    bundleScratch_ = exportBundle();
    const storage::StorageResult st = persistence_->saveBundle(bundleScratch_);
    if (st == storage::StorageResult::SUCCESS) {
        dirty_            = false;
        lastCheckpointMs_ = nowMs;
    }
    return st;
}

storage::StorageResult PredictionEngine::resetLearnedModels(ModelInvalidationReason reason) {
    durationModel_.reset(reason);
    rateModel_.reset(reason);
    floatModel_.reset(reason);
    consumptionModel_.reset(reason);
    levelEstimator_.reset();
    evaluator_.reset();
    sessionCursor_ = 0U;
    obsCursor_     = 0U;
    dirty_         = false;
    if (persistence_ != nullptr) {
        return persistence_->eraseAll();
    }
    return storage::StorageResult::SUCCESS;
}

ValidationContext PredictionEngine::buildValidationCtx() const {
    ValidationContext v{};
    v.activePrimarySensor       = cfg_.primarySensor;
    v.activeConfigRevision      = cfg_.configRevision;
    v.activeCalibrationRevision = cfg_.calibrationRevision;
    v.tankGeometryValid         = cfg_.tankGeometryValid;
    v.calibrationValid          = cfg_.calibrationValid;
    v.allowSimulated            = cfg_.allowSimulatedTraining && cfg_.isSimulationInstance;
    return v;
}

size_t PredictionEngine::processHistoricalBatch(size_t maxRecords) {
    if (learningRepo_ == nullptr || maxRecords == 0U) {
        return 0U;
    }
    const hal::TimeUs startUs = clock_.micros();
    const size_t batch = (maxRecords > app_config::PRED_PAGINATION_BATCH_SIZE)
                             ? app_config::PRED_PAGINATION_BATCH_SIZE
                             : maxRecords;

    size_t processed = 0U;

    // 1. Paginated sessions (scoped so sessBuf and obsBuf do not overlap on stack)
    learning::LearningQueryFilter f = learning::LearningQueryFilter::createProductionDefault(batch);
    f.sensorType                    = cfg_.primarySensor;
    f.configRevision                = cfg_.configRevision;
    f.calibrationRevision           = cfg_.calibrationRevision;
    f.excludeSimulated              = !(cfg_.allowSimulatedTraining && cfg_.isSimulationInstance);
    f.offset                        = sessionCursor_;

    {
        storage::PersistedPumpSession sessBuf[app_config::PRED_PAGINATION_BATCH_SIZE];
        size_t gotSess = 0U;
        if (learningRepo_->querySessions(f, sessBuf, gotSess) == storage::StorageResult::SUCCESS &&
            gotSess > 0U) {
            for (size_t i = 0U; i < gotSess; ++i) {
                ingestCompletedSession(sessBuf[i]);
                ++processed;
            }
            sessionCursor_ += gotSess;
        }
    }

    // 2. Paginated pump-OFF observations
    {
        storage::PersistedConsumptionObservation obsBuf[app_config::PRED_PAGINATION_BATCH_SIZE];
        size_t gotObs = 0U;
        if (learningRepo_->queryPumpOffObservations(
                cfg_.primarySensor, cfg_.calibrationRevision, f.excludeSimulated, obsCursor_, batch,
                obsBuf, gotObs) == storage::StorageResult::SUCCESS &&
            gotObs > 0U) {
            for (size_t i = 0U; i < gotObs; ++i) {
                ingestConsumptionObservation(obsBuf[i], storage::DataQuality::VALID,
                                             cfg_.configRevision, cfg_.calibrationRevision);
                ++processed;
            }
            obsCursor_ += gotObs;
        }
    }

    telemetry_.lastTrainingDurationUs = static_cast<uint32_t>(clock_.micros() - startUs);
    return processed;
}

bool PredictionEngine::ingestCompletedSession(const storage::PersistedPumpSession& session) {
    const hal::TimeUs startUs = clock_.micros();
    const ValidationContext vctx = buildValidationCtx();
    const SessionEligibilityResult elig =
        LearningDataValidator::validatePumpSession(session, vctx);

    if (elig.rejectedSimulated || elig.rejectedIncompatible) {
        return false;
    }
    if (elig.isAbnormal) {
        durationModel_.recordAbnormalSession();
        dirty_ = true;
        return false;
    }

    bool anyUpdated = false;
    const hal::TimeMs nowMs = clock_.millis();

    // Walk-forward chronological evaluation BEFORE updating models with this observation!
    if (elig.eligibleForDuration) {
        const DurationPrediction prePred = durationModel_.predict(
            session.startLevelPct.hasValue(), session.startLevelPct.valueOr(0.0f),
            session.endLevelPct.hasValue(), session.endLevelPct.valueOr(0.0f));
        if (prePred.available && prePred.supportingSamples >= 2U) {
            evaluator_.recordDurationOutcome(prePred.expectedSec,
                                             static_cast<float>(session.monotonicDurationSec),
                                             prePred.lowerBoundSec, prePred.upperBoundSec);
        }

        DurationObservation dObs{};
        dObs.durationSec         = session.monotonicDurationSec;
        dObs.sensorType          = session.configuredPrimarySensor;
        dObs.floatMode           = cfg_.floatMode;
        dObs.hasStartLevel       = session.startLevelPct.hasValue();
        dObs.startLevelPct       = session.startLevelPct.valueOr(0.0f);
        dObs.hasTargetLevel      = session.endLevelPct.hasValue();
        dObs.targetLevelPct      = session.endLevelPct.valueOr(0.0f);
        dObs.configRevision      = session.configRevision;
        dObs.calibrationRevision = session.calibrationRevision;
        dObs.observedAtMs        = nowMs;

        bool wasOutlier = false;
        if (durationModel_.update(dObs, wasOutlier)) {
            anyUpdated = true;
        }
    }

    if (elig.eligibleForFloatCycle) {
        FloatCycleObservation fObs{};
        fObs.controlMode          = cfg_.floatMode;
        fObs.isFillCycle          = true;
        fObs.durationSec          = session.monotonicDurationSec;
        fObs.hasCalibratedSpanVol = cfg_.hasFloatSpanVolume;
        fObs.calibratedSpanLiters = cfg_.floatSpanLiters;
        fObs.completedNormally    = session.normalCompletion;
        fObs.chatteringDetected   = false;
        fObs.configRevision       = session.configRevision;
        fObs.calibrationRevision  = session.calibrationRevision;
        fObs.observedAtMs         = nowMs;
        bool wasOutlier           = false;
        if (floatModel_.update(fObs, wasOutlier)) {
            anyUpdated = true;
        }
    }

    if (elig.eligibleForFillRate) {
        FillingRateObservation rObs{};
        rObs.sensorType                   = session.configuredPrimarySensor;
        rObs.durationSec                  = session.monotonicDurationSec;
        rObs.observedVolumeIncreaseLiters = session.estimatedVolumeDeltaLiters.valueOr(0.0f);
        rObs.tankGeometryValid            = cfg_.tankGeometryValid;
        rObs.calibrationValid             = cfg_.calibrationValid;
        rObs.configRevision               = session.configRevision;
        rObs.calibrationRevision          = session.calibrationRevision;
        rObs.observedAtMs                 = nowMs;

        // For discrete reed sensors, construct honest lower/upper volume bounds from step bounds
        if (session.startMinBoundPct.hasValue() && session.startMaxBoundPct.hasValue() &&
            session.endMinBoundPct.hasValue() && session.endMaxBoundPct.hasValue() &&
            cfg_.tankCapacityLiters > 1.0f) {
            const float minDeltaPct =
                fmaxf(1.0f, session.endMinBoundPct.value - session.startMaxBoundPct.value);
            const float maxDeltaPct =
                fmaxf(minDeltaPct, session.endMaxBoundPct.value - session.startMinBoundPct.value);
            rObs.hasIntervalBounds       = true;
            rObs.minVolumeIncreaseLiters = (minDeltaPct / 100.0f) * cfg_.tankCapacityLiters;
            rObs.maxVolumeIncreaseLiters = (maxDeltaPct / 100.0f) * cfg_.tankCapacityLiters;
        } else {
            rObs.measurementUncertaintyPct = 5.0f;
        }

        bool wasOutlier = false;
        if (rateModel_.update(rObs, wasOutlier)) {
            anyUpdated = true;
        }
    }

    const PredictionErrorSummary errSum = evaluator_.getSummary();
    durationModel_.updateAgeAndError(nowMs, errSum.durationNormalizedMaePct);
    rateModel_.updateAgeAndError(nowMs, errSum.durationNormalizedMaePct);
    floatModel_.updateAgeAndError(nowMs, errSum.durationNormalizedMaePct);

    if (anyUpdated) {
        dirty_ = true;
    }
    telemetry_.lastTrainingDurationUs = static_cast<uint32_t>(clock_.micros() - startUs);
    return anyUpdated;
}

bool PredictionEngine::ingestFloatTransition(const storage::PersistedFloatTransitionRecord& ft,
                                             storage::DataQuality quality, uint32_t configRev) {
    const ValidationContext vctx = buildValidationCtx();
    if (!LearningDataValidator::validateFloatTransition(ft, quality, configRev, vctx)) {
        return false;
    }

    // Transition into fill-request while pump was OFF represents a depletion interval!
    const bool isDepletion = !ft.commandedPumpOn &&
                             (ft.observationKind == storage::FloatObservationKind::FILL_REQUEST_RECEIVED ||
                              ft.observationKind == storage::FloatObservationKind::LOWER_POSITION_REACHED ||
                              (ft.observationKind == storage::FloatObservationKind::STATE_TRANSITION &&
                               !ft.newState));
    if (!isDepletion) {
        return false;
    }

    FloatCycleObservation fObs{};
    fObs.controlMode          = ft.controlMode;
    fObs.isFillCycle          = false;
    fObs.durationSec          = ft.timeSincePrevSec;
    fObs.hasCalibratedSpanVol = cfg_.hasFloatSpanVolume;
    fObs.calibratedSpanLiters = cfg_.floatSpanLiters;
    fObs.completedNormally    = true;
    fObs.chatteringDetected   = false;
    fObs.configRevision       = configRev;
    fObs.calibrationRevision  = cfg_.calibrationRevision;
    fObs.observedAtMs         = clock_.millis();

    bool wasOutlier = false;
    const bool ok   = floatModel_.update(fObs, wasOutlier);
    if (ok) {
        dirty_ = true;
    }
    return ok;
}

bool PredictionEngine::ingestConsumptionObservation(
    const storage::PersistedConsumptionObservation& obs, storage::DataQuality quality,
    uint32_t configRev, uint32_t calRev) {
    bool wallValid   = false;
    uint8_t hour     = 0U;
    bool isWeekend   = false;
    extractWallClockHourDay(wallValid, hour, isWeekend);

    const ValidationContext vctx = buildValidationCtx();
    const ConsumptionEligibilityResult elig =
        LearningDataValidator::validateConsumptionObservation(obs, quality, configRev, calRev,
                                                              wallValid, vctx);
    if (elig.rejectedSimulated) {
        return false;
    }

    if (elig.eligibleForFloatInterval) {
        FloatCycleObservation fObs{};
        fObs.controlMode          = cfg_.floatMode;
        fObs.isFillCycle          = false;
        fObs.durationSec          = obs.observationDurationSec;
        fObs.hasCalibratedSpanVol = cfg_.hasFloatSpanVolume;
        fObs.calibratedSpanLiters = cfg_.floatSpanLiters;
        fObs.completedNormally    = true;
        fObs.chatteringDetected   = false;
        fObs.configRevision       = configRev;
        fObs.calibrationRevision  = calRev;
        fObs.observedAtMs         = clock_.millis();
        bool wasOut               = false;
        const bool ok             = floatModel_.update(fObs, wasOut);
        if (ok) {
            dirty_ = true;
        }
        return ok;
    }

    if (!elig.eligibleForVolumetric && !elig.eligibleForLevelPct) {
        return false;
    }

    ConsumptionObservationInput in{};
    in.sensorType                  = obs.sensorType;
    in.observationDurationSec      = obs.observationDurationSec;
    in.hasVolumeDropLiters         = elig.eligibleForVolumetric;
    in.observedNetVolumeDropLiters = obs.observedNetVolumeReductionLiters.valueOr(0.0f);
    in.hasLevelDropPct             = elig.eligibleForLevelPct;
    in.observedNetLevelDropPct =
        elig.eligibleForLevelPct
            ? fmaxf(0.0f, obs.startLevelPct.value - obs.endLevelPct.value)
            : 0.0f;
    in.wallClockValid      = elig.eligibleForTimeOfDay;
    in.hourOfDay           = hour;
    in.isWeekend           = isWeekend;
    in.pumpVerifiedOff     = (obs.pumpFeedback == diagnostics::PumpFeedbackState::VERIFIED_OFF);
    in.configRevision      = configRev;
    in.calibrationRevision = calRev;
    in.observedAtMs        = clock_.millis();

    bool wasOutlier = false;
    const bool ok   = consumptionModel_.update(in, wasOutlier);
    if (ok) {
        dirty_ = true;
    }
    return ok;
}

void PredictionEngine::extractWallClockHourDay(bool& outValid, uint8_t& outHour,
                                               bool& outWeekend) const {
    outValid   = false;
    outHour    = 0U;
    outWeekend = false;
    if (timeSvc_ == nullptr || !timeSvc_->hasValidWallClock()) {
        return;
    }
    const timesvc::TimeStampRecord ts = timeSvc_->now();
    if (ts.validity != timesvc::TimeValidity::VALID_SYNCED || ts.wallClockEpochSec == 0ULL) {
        return;
    }
    outValid            = true;
    const int64_t tzSec = static_cast<int64_t>(timeSvc_->getTimezoneOffsetMinutes()) * 60LL;
    const int64_t local = static_cast<int64_t>(ts.wallClockEpochSec) + tzSec;
    const uint64_t secs = (local > 0LL) ? static_cast<uint64_t>(local) : ts.wallClockEpochSec;
    outHour             = static_cast<uint8_t>((secs / 3600ULL) % 24ULL);
    // Unix epoch 1970-01-01 was Thursday (day 4); Saturday=6, Sunday=0
    const uint64_t days = secs / 86400ULL;
    const uint8_t dow   = static_cast<uint8_t>((days + 4ULL) % 7ULL);
    outWeekend          = (dow == 0U || dow == 6U);
}

void PredictionEngine::stepEvaluation(const LiveControlObservation& live,
                                      const safety::SafetyManager* safetyManager) {
    const hal::TimeUs startUs = clock_.micros();
    const hal::TimeMs nowMs   = (live.timestampMs != 0U) ? live.timestampMs : clock_.millis();

    bool wallValid = false;
    uint8_t hour   = 0U;
    bool isWeekend = false;
    extractWallClockHourDay(wallValid, hour, isWeekend);

    const NetFillingRateEstimate rateEst = rateModel_.estimate();
    const NetDepletionEstimate depEst    = consumptionModel_.estimate(wallValid, hour, isWeekend);

    // 1. Sensor recovery reconciliation OR bounded water-balance propagation (Sections 17 & 18)
    if (live.directMeasurementValid || live.secondaryMeasurementValid) {
        const ReconciliationResult rec = levelEstimator_.anchorOrReconcileMeasured(
            live.measuredLevelPct, live.hasVolumeLiters, live.measuredVolumeLiters,
            cfg_.tankCapacityLiters, live.sensorUncertaintyPct, live.isFloatOnly, nowMs);
        if (rec.reconciled) {
            const WaterLevelEstimate& prevEst = levelEstimator_.getEstimate();
            evaluator_.recordLevelOutcome(live.measuredLevelPct - rec.levelResidualPct,
                                          live.measuredLevelPct, prevEst.lowerLevelPct,
                                          prevEst.upperLevelPct);
            if (live.hasVolumeLiters) {
                evaluator_.recordVolumeOutcome(live.measuredVolumeLiters - rec.volumeResidualLiters,
                                               live.measuredVolumeLiters, prevEst.lowerVolumeLiters,
                                               prevEst.upperVolumeLiters);
            }
        }
    } else {
        levelEstimator_.stepEstimate(
            nowMs, live.pumpCommandedOn, live.pumpVerifiedRunning, rateEst.available,
            rateEst.nominalLitersPerMin, rateEst.lowerLitersPerMin, rateEst.upperLitersPerMin,
            depEst.available && depEst.volumetricAvailable, depEst.nominalLitersPerHour,
            depEst.lowerLitersPerHour, depEst.upperLitersPerHour,
            durationModel_.getMetadata().modelRevision, live.unexpectedCondition);
    }

    // Refresh model ages & error stats
    const PredictionErrorSummary errSum = evaluator_.getSummary();
    durationModel_.updateAgeAndError(nowMs, errSum.durationNormalizedMaePct);
    rateModel_.updateAgeAndError(nowMs, errSum.durationNormalizedMaePct);
    floatModel_.updateAgeAndError(nowMs, errSum.durationNormalizedMaePct);
    consumptionModel_.updateAgeAndError(nowMs, errSum.durationNormalizedMaePct);

    updateTelemetryAndRecommendation(live, safetyManager);
    telemetry_.lastComputeDurationUs = static_cast<uint32_t>(clock_.micros() - startUs);
    ++telemetry_.snapshotSequence;
}

void PredictionEngine::updateTelemetryAndRecommendation(
    const LiveControlObservation& live, const safety::SafetyManager* safetyManager) {
    const hal::TimeMs nowMs = (live.timestampMs != 0U) ? live.timestampMs : clock_.millis();
    bool wallValid          = false;
    uint8_t hour            = 0U;
    bool isWeekend          = false;
    extractWallClockHourDay(wallValid, hour, isWeekend);

    const ModelMetadata& dm = durationModel_.getMetadata();
    const ModelMetadata& rm = rateModel_.getMetadata();
    const ModelMetadata& fm = floatModel_.getMetadata();
    const ModelMetadata& cm = consumptionModel_.getMetadata();
    const ModelMetadata& primaryMeta =
        (cfg_.primarySensor == sensors::SensorType::FLOAT_SWITCH) ? fm : dm;

    telemetry_.engineInitialized                   = initialized_;
    telemetry_.predictivePhysicalActivationAllowed = false;
    telemetry_.activeSensorType                    = cfg_.primarySensor;
    telemetry_.configRevision                      = cfg_.configRevision;
    telemetry_.calibrationRevision                 = cfg_.calibrationRevision;

    telemetry_.overallState          = primaryMeta.state;
    telemetry_.durationModelState    = dm.state;
    telemetry_.rateModelState        = rm.state;
    telemetry_.floatModelState       = fm.state;
    telemetry_.consumptionModelState = cm.state;

    telemetry_.completedLearningSamples = primaryMeta.trainingSampleCount;
    telemetry_.minRequiredSamples       = cfg_.minValidSessions;
    telemetry_.modelRevision            = primaryMeta.modelRevision;
    telemetry_.modelAgeSec              = primaryMeta.modelAgeSec;
    telemetry_.invalidationReason       = primaryMeta.invalidationReason;

    const DurationPrediction dp = durationModel_.predict(false, 0.0f, true,
                                                         cfg_.autoStopThresholdPct);
    telemetry_.avgFillDurationAvailable      = (durationModel_.getGlobalStats().count() > 0U);
    telemetry_.avgFillDurationSec            = durationModel_.getGlobalStats().mean();
    telemetry_.expectedFillDurationAvailable = dp.available;
    telemetry_.expectedFillDurationSec       = dp.expectedSec;
    telemetry_.expectedFillLowerSec          = dp.lowerBoundSec;
    telemetry_.expectedFillUpperSec          = dp.upperBoundSec;

    const NetFillingRateEstimate re    = rateModel_.estimate();
    telemetry_.netFillRateAvailable    = re.available;
    telemetry_.netFillRateLpm          = re.nominalLitersPerMin;
    telemetry_.netFillRateLowerLpm     = re.lowerLitersPerMin;
    telemetry_.netFillRateUpperLpm     = re.upperLitersPerMin;

    const NetDepletionEstimate de      = consumptionModel_.estimate(wallValid, hour, isWeekend);
    telemetry_.netDepletionRateAvailable = de.available && de.volumetricAvailable;
    telemetry_.netDepletionLph           = de.nominalLitersPerHour;
    telemetry_.usedTimeOfDayBucket       = de.usedTimeOfDayBucket;

    const WaterLevelEstimate& we       = levelEstimator_.getEstimate();
    telemetry_.levelSource             = we.source;
    telemetry_.estimatedLevelAvailable = we.available && we.levelPctAvailable;
    telemetry_.estimatedLevelPct       = we.estimatedLevelPct;
    telemetry_.estimatedLevelLowerPct  = we.lowerLevelPct;
    telemetry_.estimatedLevelUpperPct  = we.upperLevelPct;
    telemetry_.estimatedVolumeLiters   = we.estimatedVolumeLiters;
    telemetry_.estimateAgeSec          = we.estimateAgeSec;

    // Time-to-Full
    TimeToFullInput ttfIn{};
    ttfIn.primarySensor        = cfg_.primarySensor;
    ttfIn.configValid          = true;
    ttfIn.calibrationValid     = cfg_.calibrationValid;
    ttfIn.tankVolumeAvailable  = cfg_.tankGeometryValid;
    ttfIn.tankCapacityLiters   = cfg_.tankCapacityLiters;
    ttfIn.hasCurrentVolume     = we.volumeAvailable;
    ttfIn.currentVolumeLiters  = we.estimatedVolumeLiters;
    ttfIn.targetLevelPct       = cfg_.autoStopThresholdPct;
    ttfIn.pumpCurrentlyRunning = live.pumpCommandedOn;
    ttfIn.elapsedCurrentRunSec = live.currentPumpRunSec;
    ttfIn.floatCycleStartKnown = live.floatCycleStartKnown;

    const TimeToFullResult ttf =
        TimeToFullEstimator::compute(ttfIn, rateModel_, durationModel_, floatModel_);
    telemetry_.timeToFullAvailable = ttf.available;
    telemetry_.timeToFullSec       = ttf.expectedDurationSec;
    telemetry_.timeToFullLowerSec  = ttf.lowerDurationSec;
    telemetry_.timeToFullUpperSec  = ttf.upperDurationSec;

    // Time-to-Refill
    TimeToRefillInput ttrIn{};
    ttrIn.primarySensor           = cfg_.primarySensor;
    ttrIn.configValid             = true;
    ttrIn.calibrationValid        = cfg_.calibrationValid;
    ttrIn.tankVolumeAvailable     = cfg_.tankGeometryValid;
    ttrIn.tankCapacityLiters      = cfg_.tankCapacityLiters;
    ttrIn.hasCurrentVolume        = we.volumeAvailable;
    ttrIn.currentVolumeLiters     = we.estimatedVolumeLiters;
    ttrIn.startThresholdPct       = cfg_.autoStartThresholdPct;
    ttrIn.wallClockValid          = wallValid;
    ttrIn.hourOfDay               = hour;
    ttrIn.isWeekend               = isWeekend;
    ttrIn.floatSinceLastFillKnown = live.floatSinceLastFillKnown;
    ttrIn.elapsedSinceLastFillSec = live.elapsedSinceLastFillSec;

    const TimeToRefillResult ttr = TimeToRefillEstimator::compute(ttrIn, consumptionModel_,
                                                                  floatModel_);
    telemetry_.timeToRefillAvailable = ttr.available;
    telemetry_.timeToRefillSec       = ttr.expectedSec;
    telemetry_.timeToRefillLowerSec  = ttr.lowerBoundSec;
    telemetry_.timeToRefillUpperSec  = ttr.upperBoundSec;

    telemetry_.errorSummary = evaluator_.getSummary();

    // Confidence assessment
    ConfidenceInput cIn{};
    cIn.modelState                   = primaryMeta.state;
    cIn.validSampleCount             = primaryMeta.trainingSampleCount;
    cIn.effectiveSampleCount         = primaryMeta.effectiveSampleCount;
    cIn.minRequiredSamples           = cfg_.minValidSessions;
    cIn.modelAgeSec                  = primaryMeta.modelAgeSec;
    cIn.estimateAgeSec               = we.estimateAgeSec;
    cIn.uncertaintyHalfWidthPct      = we.uncertaintyHalfWidthPct;
    cIn.normalizedMaePct             = telemetry_.errorSummary.durationNormalizedMaePct;
    cIn.sensorConfigCompatible       = true;
    cIn.calibrationCompatible        = (cfg_.primarySensor == sensors::SensorType::FLOAT_SWITCH)
                                           ? true
                                           : cfg_.calibrationValid;
    cIn.installationVerified         = cfg_.installationVerified;
    cIn.independentFeedbackAvailable = live.pumpVerifiedRunning || live.independentOverflowAvailable;
    cIn.measurementDegraded          = !live.directMeasurementValid;

    const ConfidenceAssessment conf = PredictionConfidenceEvaluator::evaluate(cIn);
    telemetry_.confidenceLevel      = conf.level;
    telemetry_.confidenceScorePct   = conf.readinessIndexPct;
    telemetry_.unavailableReason    = ttf.available ? PredictionUnavailableReason::NONE
                                                    : ttf.unavailableReason;

    // Predictive maintenance anomaly indicators (Section 30 — evidence-backed, no false diagnoses)
    PredictiveAnomalyFlags af{};
    af.durationTrendSecPerCycle = durationModel_.recentDurationSlopeSecPerCycle();
    af.fillRateTrendLpmPerCycle = rateModel_.getNominalStats().recentSlope();
    af.increasingFillingDuration =
        (durationModel_.getGlobalStats().count() >= 6U) &&
        (af.durationTrendSecPerCycle > 0.03f * durationModel_.getGlobalStats().mean());
    af.decliningNetFillRate     = rateModel_.isDecliningTrend();
    af.increasingCycleFrequency = floatModel_.isCycleFrequencyIncreasing();
    af.repeatedAbnormalSessions = (dm.abnormalCount >= 3U || fm.abnormalCount >= 3U);
    af.increasingPredictionError = telemetry_.errorSummary.errorIncreasingTrend;
    af.modelDriftDetected =
        durationModel_.isDriftDetected() || rateModel_.getNominalStats().isDriftDetected();
    telemetry_.anomalies = af;

    // Build structured advisory recommendation (Section 24 & 25)
    PredictiveRecommendationRecord rec{};
    rec.recommendationId            = nextRecommendationId_++;
    rec.createdAtMs                 = nowMs;
    rec.expiresAtMs                 = nowMs + app_config::PRED_MAX_RECOMMENDATION_AGE_MS;
    rec.modelRevision               = primaryMeta.modelRevision;
    rec.configRevision              = cfg_.configRevision;
    rec.hasEstimatedLevel           = we.available && we.levelPctAvailable;
    rec.estimatedLevelPct           = we.estimatedLevelPct;
    rec.lowerLevelBoundPct          = we.lowerLevelPct;
    rec.upperLevelBoundPct          = we.upperLevelPct;
    rec.expectedTargetDurationSec   = ttf.available ? static_cast<uint32_t>(ttf.expectedDurationSec)
                                                    : 0UL;
    rec.confidenceLevel             = conf.level;
    rec.confidenceScorePct          = conf.readinessIndexPct;
    rec.supportingSamples           = static_cast<uint16_t>(
        primaryMeta.trainingSampleCount > 65535U ? 65535U : primaryMeta.trainingSampleCount);
    rec.requiresIndependentOverflow = true;
    rec.requiresDryRunProtection    = true;

    const uint32_t cappedDur = static_cast<uint32_t>(
        fminf(static_cast<float>(cfg_.maxConfiguredRuntimeSec),
              app_config::PRED_RUNTIME_CAP_FACTOR *
                  (ttf.available ? ttf.expectedDurationSec : dp.expectedSec)));
    rec.proposedDurationSec     = cappedDur;
    rec.maxPermittedDurationSec = cfg_.maxConfiguredRuntimeSec;

    if (af.increasingFillingDuration || af.decliningNetFillRate) {
        rec.type = RecommendationType::ABNORMAL_FILLING_SUSPECTED;
        snprintf(rec.supportingEvidence, sizeof(rec.supportingEvidence), "fill_trend_degrading");
    } else if (!live.directMeasurementValid && !live.secondaryMeasurementValid &&
               we.available && we.estimatedLevelPct <= cfg_.autoStartThresholdPct &&
               conf.meetsPredictiveThreshold && cappedDur > 0UL) {
        rec.type = RecommendationType::PREDICTIVE_START_CANDIDATE;
        snprintf(rec.supportingEvidence, sizeof(rec.supportingEvidence), "sensorless_est_low");
    } else if (!live.directMeasurementValid && live.pumpCommandedOn &&
               ttf.available && ttf.expectedDurationSec <= 10.0f) {
        rec.type = RecommendationType::PREDICTIVE_STOP_CANDIDATE;
        snprintf(rec.supportingEvidence, sizeof(rec.supportingEvidence), "est_target_reached");
    } else if (!live.directMeasurementValid) {
        rec.type = RecommendationType::SENSOR_CHECK_RECOMMENDED;
        snprintf(rec.supportingEvidence, sizeof(rec.supportingEvidence), "primary_sensor_unavail");
    } else if (ttr.available && ttr.expectedSec <= 1800.0f) {
        rec.type = RecommendationType::REFILL_LIKELY_SOON;
        snprintf(rec.supportingEvidence, sizeof(rec.supportingEvidence), "refill_within_30m");
    } else if (live.pumpCommandedOn && ttf.available) {
        rec.type = RecommendationType::FILLING_DURATION_ESTIMATE;
        snprintf(rec.supportingEvidence, sizeof(rec.supportingEvidence), "active_fill_est");
    } else {
        rec.type = RecommendationType::CONTINUE_MONITORING;
        snprintf(rec.supportingEvidence, sizeof(rec.supportingEvidence), "normal_monitoring");
    }

    // Vet predictive start candidates through SafetyManager if attached (NEVER bypasses safety!)
    if (safetyManager != nullptr) {
        safety::PredictivePumpingProposal prop{};
        prop.estimatedWaterLevelPct       = we.estimatedLevelPct;
        prop.lowerLevelBoundPct           = we.lowerLevelPct;
        prop.upperLevelBoundPct           = we.upperLevelPct;
        prop.predictionConfidencePct      = conf.readinessIndexPct;
        prop.predictionAgeMs              = we.estimateAgeSec * 1000UL;
        prop.proposedDurationSec          = rec.proposedDurationSec;
        prop.maxPermittedDurationSec      = rec.maxPermittedDurationSec;
        prop.supportingHistoryCycles      = rec.supportingSamples;
        prop.directSensorAvailable        = live.directMeasurementValid;
        prop.modelRevision                = rec.modelRevision;
        prop.configRevision               = rec.configRevision;
        prop.createdAtMs                  = rec.createdAtMs;
        prop.expiresAtMs                  = rec.expiresAtMs;
        prop.modelReady                   = primaryMeta.ready;
        prop.highLevelSafetyActive        = live.highLevelSafetyActive;
        prop.independentOverflowAvailable = live.independentOverflowAvailable;
        prop.dryRunProtectionAvailable    = live.dryRunProtectionAvailable;
        prop.isPhysicalRelay              = !cfg_.isSimulationInstance;

        const safety::PredictiveAuthorizationResult auth =
            safetyManager->evaluatePredictiveProposal(prop);
        rec.safetyEvaluated                 = true;
        rec.safetyPermitted                 = auth.permitted;
        rec.safetyRejection                 = auth.reason;
        telemetry_.predictiveOperationAvailable = auth.permitted;
        telemetry_.predictiveRejectionReason    = auth.reason;
    } else {
        rec.safetyEvaluated                 = false;
        rec.safetyPermitted                 = false;
        rec.safetyRejection = safety::PredictiveRejectionReason::PREDICTIVE_MODE_DISABLED;
        telemetry_.predictiveOperationAvailable = false;
        telemetry_.predictiveRejectionReason =
            safety::PredictiveRejectionReason::PREDICTIVE_MODE_DISABLED;
    }

    telemetry_.latestRecommendation = rec;
}

bool PredictionEngine::isReady() const {
    const ModelMetadata& m = (cfg_.primarySensor == sensors::SensorType::FLOAT_SWITCH)
                                 ? floatModel_.getMetadata()
                                 : durationModel_.getMetadata();
    return initialized_ && m.ready &&
           telemetry_.confidenceScorePct >= app_config::PRED_MIN_READY_CONFIDENCE_PCT;
}

pump::PredictiveRecommendation PredictionEngine::evaluate() const {
    pump::PredictiveRecommendation out{};
    out.available                 = isReady();
    out.recommendStart            = (telemetry_.latestRecommendation.type ==
                                         RecommendationType::PREDICTIVE_START_CANDIDATE &&
                                     telemetry_.latestRecommendation.safetyPermitted);
    out.maxRecommendedDurationSec = telemetry_.latestRecommendation.proposedDurationSec;
    out.confidencePct             = telemetry_.confidenceScorePct;
    return out;
}

}  // namespace prediction
}  // namespace tankview
