#include "FillingDurationModel.h"

#include <math.h>

namespace tankview {
namespace prediction {

FillingDurationModel::FillingDurationModel(uint16_t minSamplesForReady)
    : minSamplesForReady_(minSamplesForReady == 0U ? app_config::PRED_MIN_VALID_SESSIONS
                                                   : minSamplesForReady),
      meta_{},
      globalStats_(app_config::PRED_DEFAULT_EWMA_ALPHA, app_config::PRED_OUTLIER_MAD_MULTIPLIER) {
    meta_.modelId    = 1U;
    meta_.modelType  = ModelType::FILLING_DURATION;
    meta_.state      = ModelState::UNTRAINED;
    meta_.sensorType = sensors::SensorType::FLOAT_SWITCH;
}

void FillingDurationModel::configure(sensors::SensorType sensorType, uint32_t configRevision,
                                     uint32_t calibrationRevision, uint16_t minSamplesForReady) {
    minSamplesForReady_ = (minSamplesForReady == 0U) ? app_config::PRED_MIN_VALID_SESSIONS
                                                     : minSamplesForReady;

    const bool sensorChanged =
        (meta_.trainingSampleCount > 0U && meta_.sensorType != sensorType);
    const bool cfgChanged =
        (meta_.trainingSampleCount > 0U && meta_.configRevision != 0U &&
         configRevision != 0U && meta_.configRevision != configRevision);
    const bool calChanged =
        (meta_.trainingSampleCount > 0U && meta_.calibrationRevision != 0U &&
         calibrationRevision != 0U && meta_.calibrationRevision != calibrationRevision);

    if (sensorChanged) {
        invalidate(ModelInvalidationReason::SENSOR_TYPE_CHANGED);
    } else if (cfgChanged) {
        invalidate(ModelInvalidationReason::TANK_CONFIG_CHANGED);
    } else if (calChanged) {
        invalidate(ModelInvalidationReason::CALIBRATION_CHANGED);
    }

    meta_.sensorType          = sensorType;
    meta_.configRevision      = configRevision;
    meta_.calibrationRevision = calibrationRevision;
}

void FillingDurationModel::reset(ModelInvalidationReason reason) {
    globalStats_.reset();
    for (size_t i = 0U; i < kMaxGroups; ++i) {
        groups_[i].reset();
    }
    meta_.trainingSampleCount  = 0U;
    meta_.effectiveSampleCount = 0.0f;
    meta_.outlierCount         = 0U;
    meta_.abnormalCount        = 0U;
    meta_.lastTrainingMs       = 0U;
    meta_.modelAgeSec          = 0U;
    meta_.normalizedMaePct     = 0.0f;
    meta_.ready                = false;
    meta_.invalidationReason   = reason;
    meta_.state                = ModelState::UNTRAINED;
    ++meta_.modelRevision;
}

void FillingDurationModel::invalidate(ModelInvalidationReason reason) {
    reset(reason);
    meta_.state = ModelState::INVALIDATED;
}

uint8_t FillingDurationModel::resolveGroupBucket(bool hasStartLevel, float startLevelPct,
                                                 bool hasTargetLevel,
                                                 float targetLevelPct) const {
    if (!hasStartLevel || !hasTargetLevel) {
        return 3U;  // Float or unknown level band
    }
    const float span = targetLevelPct - startLevelPct;
    if (span >= 55.0f) {
        return 0U;  // Deep fill
    }
    if (span >= 25.0f) {
        return 1U;  // Standard fill
    }
    return 2U;  // Shallow top-off
}

bool FillingDurationModel::update(const DurationObservation& obs, bool& outWasOutlier) {
    outWasOutlier = false;
    if (obs.durationSec == 0UL || obs.durationSec > app_config::PUMP_HARD_MAX_RUNTIME_SEC) {
        outWasOutlier = true;
        return false;
    }

    // Reject incompatible revisions if model already trained on a specific configuration
    if (meta_.trainingSampleCount > 0U) {
        if (obs.sensorType != meta_.sensorType) {
            return false;
        }
        if (meta_.configRevision != 0U && obs.configRevision != 0U &&
            obs.configRevision != meta_.configRevision) {
            return false;
        }
    } else {
        meta_.sensorType          = obs.sensorType;
        meta_.configRevision      = obs.configRevision;
        meta_.calibrationRevision = obs.calibrationRevision;
    }

    const uint8_t bucket = resolveGroupBucket(obs.hasStartLevel, obs.startLevelPct,
                                              obs.hasTargetLevel, obs.targetLevelPct);
    const float durF     = static_cast<float>(obs.durationSec);

    bool groupOutlier = false;
    const bool acceptedGroup = groups_[bucket].update(durF, groupOutlier);
    const bool acceptedGlobal = globalStats_.update(durF, outWasOutlier);

    if (!acceptedGroup && !acceptedGlobal) {
        meta_.outlierCount = globalStats_.outlierCount();
        return false;
    }

    meta_.trainingSampleCount  = globalStats_.count();
    meta_.effectiveSampleCount = globalStats_.effectiveCount();
    meta_.outlierCount         = globalStats_.outlierCount();
    meta_.lastTrainingMs       = obs.observedAtMs;
    meta_.modelAgeSec          = 0U;
    meta_.invalidationReason   = ModelInvalidationReason::NONE;
    ++meta_.modelRevision;
    refreshState();
    return true;
}

void FillingDurationModel::recordAbnormalSession() {
    ++meta_.abnormalCount;
    refreshState();
}

DurationPrediction FillingDurationModel::predict(bool hasStartLevel, float startLevelPct,
                                                 bool hasTargetLevel,
                                                 float targetLevelPct) const {
    DurationPrediction p{};
    p.available = false;
    if (meta_.state == ModelState::INVALIDATED || meta_.state == ModelState::STATE_DISABLED ||
        globalStats_.count() == 0U) {
        return p;
    }

    const uint8_t bucket =
        resolveGroupBucket(hasStartLevel, startLevelPct, hasTargetLevel, targetLevelPct);
    const bool useGroup  = (groups_[bucket].count() >= 3U);
    const OnlineStatistics& st = useGroup ? groups_[bucket] : globalStats_;

    // Blend recent EWMA (60%) and robust median (40%) to resist single-sample bias
    const float expected = (st.count() >= 3U) ? (0.60f * st.ewma() + 0.40f * st.median())
                                              : st.mean();

    // Conservative uncertainty bounds during early learning
    float sd = st.stddev();
    const float earlyFloor = expected * ((st.count() < minSamplesForReady_) ? 0.30f : 0.08f);
    if (sd < earlyFloor) {
        sd = earlyFloor;
    }
    const float margin = 1.96f * sd;

    p.available         = true;
    p.expectedSec       = expected;
    p.lowerBoundSec     = fmaxf(1.0f, expected - margin);
    p.upperBoundSec     = expected + margin;
    p.stddevSec         = sd;
    p.supportingSamples = st.count();
    p.groupBucketId     = bucket;
    return p;
}

void FillingDurationModel::updateAgeAndError(hal::TimeMs nowMs, float normalizedMaePct) {
    if (meta_.lastTrainingMs != 0U && meta_.trainingSampleCount > 0U) {
        meta_.modelAgeSec = (nowMs - meta_.lastTrainingMs) / 1000UL;
    }
    meta_.normalizedMaePct = normalizedMaePct;
    refreshState();
}

void FillingDurationModel::refreshState() {
    if (meta_.state == ModelState::INVALIDATED || meta_.state == ModelState::STATE_DISABLED) {
        meta_.ready = false;
        return;
    }
    if (meta_.trainingSampleCount == 0U) {
        meta_.state = ModelState::UNTRAINED;
        meta_.ready = false;
        return;
    }
    if (meta_.modelAgeSec > app_config::PRED_MODEL_STALE_AGE_SEC) {
        meta_.state = ModelState::STALE;
        meta_.ready = false;
        return;
    }
    if (meta_.trainingSampleCount < minSamplesForReady_) {
        meta_.state = (meta_.trainingSampleCount >= 2U) ? ModelState::LEARNING
                                                        : ModelState::COLLECTING_DATA;
        meta_.ready = false;
        return;
    }

    // Readiness requires BOTH minimum samples AND acceptable error/consistency (Section 10)
    const float cv = (globalStats_.mean() > 1e-3f) ? (globalStats_.stddev() / globalStats_.mean())
                                                   : 1.0f;
    if (meta_.normalizedMaePct > app_config::PRED_MAX_READY_NORM_MAE_PCT || cv > 0.45f ||
        globalStats_.isDriftDetected()) {
        meta_.state = ModelState::DEGRADED;
        meta_.ready = false;
        return;
    }

    meta_.state = ModelState::READY;
    meta_.ready = true;
}

void FillingDurationModel::restoreFromPersistence(const ModelMetadata& meta,
                                                  const OnlineStatistics& globalSt,
                                                  const OnlineStatistics* groupArr,
                                                  size_t groupCount) {
    meta_        = meta;
    globalStats_ = globalSt;
    const size_t n = (groupCount > kMaxGroups) ? kMaxGroups : groupCount;
    for (size_t i = 0U; i < n; ++i) {
        groups_[i] = groupArr[i];
    }
    refreshState();
}

}  // namespace prediction
}  // namespace tankview
