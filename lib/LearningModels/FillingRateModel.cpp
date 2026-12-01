#include "FillingRateModel.h"

#include <math.h>

namespace tankview {
namespace prediction {

FillingRateModel::FillingRateModel(uint16_t minSamplesForReady)
    : minSamplesForReady_(minSamplesForReady == 0U ? app_config::PRED_MIN_VALID_SESSIONS
                                                   : minSamplesForReady),
      meta_{},
      nominalLpm_(app_config::PRED_DEFAULT_EWMA_ALPHA, app_config::PRED_OUTLIER_MAD_MULTIPLIER),
      lowerLpm_(app_config::PRED_DEFAULT_EWMA_ALPHA, app_config::PRED_OUTLIER_MAD_MULTIPLIER),
      upperLpm_(app_config::PRED_DEFAULT_EWMA_ALPHA, app_config::PRED_OUTLIER_MAD_MULTIPLIER),
      discreteBased_(false) {
    meta_.modelId    = 2U;
    meta_.modelType  = ModelType::FILLING_RATE;
    meta_.state      = ModelState::UNTRAINED;
    meta_.sensorType = sensors::SensorType::NONE;
}

void FillingRateModel::configure(sensors::SensorType sensorType, uint32_t configRevision,
                                 uint32_t calibrationRevision, uint16_t minSamplesForReady) {
    minSamplesForReady_ = (minSamplesForReady == 0U) ? app_config::PRED_MIN_VALID_SESSIONS
                                                     : minSamplesForReady;

    if (meta_.trainingSampleCount > 0U) {
        if (meta_.sensorType != sensorType) {
            invalidate(ModelInvalidationReason::SENSOR_TYPE_CHANGED);
        } else if (meta_.configRevision != 0U && configRevision != 0U &&
                   meta_.configRevision != configRevision) {
            invalidate(ModelInvalidationReason::TANK_CONFIG_CHANGED);
        } else if (meta_.calibrationRevision != 0U && calibrationRevision != 0U &&
                   meta_.calibrationRevision != calibrationRevision) {
            invalidate(ModelInvalidationReason::CALIBRATION_CHANGED);
        }
    }

    meta_.sensorType          = sensorType;
    meta_.configRevision      = configRevision;
    meta_.calibrationRevision = calibrationRevision;
    discreteBased_            = (sensorType == sensors::SensorType::RESISTIVE_REED);
}

void FillingRateModel::reset(ModelInvalidationReason reason) {
    nominalLpm_.reset();
    lowerLpm_.reset();
    upperLpm_.reset();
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

void FillingRateModel::invalidate(ModelInvalidationReason reason) {
    reset(reason);
    meta_.state = ModelState::INVALIDATED;
}

bool FillingRateModel::update(const FillingRateObservation& obs, bool& outWasOutlier) {
    outWasOutlier = false;

    // Require valid tank geometry, valid calibration, and calibrated continuous/discrete sensor
    if (!obs.tankGeometryValid || !obs.calibrationValid || obs.durationSec < 10UL ||
        obs.observedVolumeIncreaseLiters <= 0.0f ||
        (obs.sensorType != sensors::SensorType::PRESSURE_HX710 &&
         obs.sensorType != sensors::SensorType::RESISTIVE_REED)) {
        outWasOutlier = true;
        return false;
    }

    const float durMin = static_cast<float>(obs.durationSec) / 60.0f;
    const float nomRate = obs.observedVolumeIncreaseLiters / durMin;

    // Reject physically implausible rates
    if (!isfinite(nomRate) || nomRate < kMinPlausibleRateLpm || nomRate > kMaxPlausibleRateLpm) {
        outWasOutlier = true;
        ++meta_.abnormalCount;
        return false;
    }

    float loRate = nomRate;
    float hiRate = nomRate;
    if (obs.hasIntervalBounds && obs.maxVolumeIncreaseLiters >= obs.minVolumeIncreaseLiters) {
        loRate = fmaxf(kMinPlausibleRateLpm * 0.5f, obs.minVolumeIncreaseLiters / durMin);
        hiRate = fminf(kMaxPlausibleRateLpm, obs.maxVolumeIncreaseLiters / durMin);
    } else {
        const float uncFrac = fmaxf(0.03f, fminf(0.40f, obs.measurementUncertaintyPct / 100.0f));
        loRate = fmaxf(0.1f, nomRate * (1.0f - uncFrac));
        hiRate = nomRate * (1.0f + uncFrac);
    }

    if (meta_.trainingSampleCount == 0U) {
        meta_.sensorType          = obs.sensorType;
        meta_.configRevision      = obs.configRevision;
        meta_.calibrationRevision = obs.calibrationRevision;
        discreteBased_            = (obs.sensorType == sensors::SensorType::RESISTIVE_REED);
    }

    if (!nominalLpm_.update(nomRate, outWasOutlier)) {
        meta_.outlierCount = nominalLpm_.outlierCount();
        return false;
    }

    bool dummyOut = false;
    lowerLpm_.update(loRate, dummyOut);
    upperLpm_.update(hiRate, dummyOut);

    meta_.trainingSampleCount  = nominalLpm_.count();
    meta_.effectiveSampleCount = nominalLpm_.effectiveCount();
    meta_.outlierCount         = nominalLpm_.outlierCount();
    meta_.lastTrainingMs       = obs.observedAtMs;
    meta_.modelAgeSec          = 0U;
    meta_.invalidationReason   = ModelInvalidationReason::NONE;
    ++meta_.modelRevision;
    refreshState();
    return true;
}

NetFillingRateEstimate FillingRateModel::estimate() const {
    NetFillingRateEstimate est{};
    est.available              = false;
    est.isVerifiedPumpFlow     = false;  // Never claim verified pump flow without flow meter
    est.isDiscreteIntervalBased = discreteBased_;

    if (meta_.state == ModelState::INVALIDATED || meta_.state == ModelState::STATE_DISABLED ||
        nominalLpm_.count() == 0U) {
        return est;
    }

    const float nom = (nominalLpm_.count() >= 3U)
                          ? (0.65f * nominalLpm_.ewma() + 0.35f * nominalLpm_.median())
                          : nominalLpm_.mean();
    const float sd  = nominalLpm_.stddev();
    float lo        = (lowerLpm_.count() > 0U) ? fminf(lowerLpm_.ewma(), nom - sd) : (nom - sd);
    float hi        = (upperLpm_.count() > 0U) ? fmaxf(upperLpm_.ewma(), nom + sd) : (nom + sd);
    if (lo < 0.1f) {
        lo = 0.1f;
    }
    if (hi < nom) {
        hi = nom;
    }

    est.available           = true;
    est.nominalLitersPerMin = nom;
    est.lowerLitersPerMin   = lo;
    est.upperLitersPerMin   = hi;
    est.stddevLitersPerMin  = sd;
    est.supportingSamples   = nominalLpm_.count();
    return est;
}

bool FillingRateModel::isDecliningTrend() const {
    if (nominalLpm_.count() < 6U) {
        return false;
    }
    const float slope = nominalLpm_.recentSlope();
    // Flag sustained decline if slope drops > 2% of mean per cycle AND recent EWMA < 85% of mean
    return (slope < -(0.02f * nominalLpm_.mean())) && (nominalLpm_.ewma() < 0.85f * nominalLpm_.mean());
}

void FillingRateModel::updateAgeAndError(hal::TimeMs nowMs, float normalizedMaePct) {
    if (meta_.lastTrainingMs != 0U && meta_.trainingSampleCount > 0U) {
        meta_.modelAgeSec = (nowMs - meta_.lastTrainingMs) / 1000UL;
    }
    meta_.normalizedMaePct = normalizedMaePct;
    refreshState();
}

void FillingRateModel::refreshState() {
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
    const float cv =
        (nominalLpm_.mean() > 1e-3f) ? (nominalLpm_.stddev() / nominalLpm_.mean()) : 1.0f;
    if (meta_.normalizedMaePct > app_config::PRED_MAX_READY_NORM_MAE_PCT || cv > 0.45f ||
        nominalLpm_.isDriftDetected()) {
        meta_.state = ModelState::DEGRADED;
        meta_.ready = false;
        return;
    }
    meta_.state = ModelState::READY;
    meta_.ready = true;
}

void FillingRateModel::restoreFromPersistence(const ModelMetadata& meta,
                                              const OnlineStatistics& nom,
                                              const OnlineStatistics& low,
                                              const OnlineStatistics& high) {
    meta_          = meta;
    nominalLpm_    = nom;
    lowerLpm_      = low;
    upperLpm_      = high;
    discreteBased_ = (meta_.sensorType == sensors::SensorType::RESISTIVE_REED);
    refreshState();
}

}  // namespace prediction
}  // namespace tankview
