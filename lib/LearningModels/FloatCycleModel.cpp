#include "FloatCycleModel.h"

#include <math.h>

namespace tankview {
namespace prediction {

FloatCycleModel::FloatCycleModel(uint16_t minCyclesForReady)
    : minCyclesForReady_(minCyclesForReady == 0U ? app_config::PRED_MIN_FLOAT_CYCLES
                                                 : minCyclesForReady),
      controlMode_(sensors::FloatControlMode::CABLE_HYSTERESIS),
      hasCalibratedSpanVol_(false),
      calibratedSpanLiters_(0.0f),
      meta_{},
      fillDurSec_(app_config::PRED_DEFAULT_EWMA_ALPHA, app_config::PRED_OUTLIER_MAD_MULTIPLIER),
      depletionSec_(app_config::PRED_DEFAULT_EWMA_ALPHA, app_config::PRED_OUTLIER_MAD_MULTIPLIER) {
    meta_.modelId    = 3U;
    meta_.modelType  = ModelType::FLOAT_CYCLE;
    meta_.state      = ModelState::UNTRAINED;
    meta_.sensorType = sensors::SensorType::FLOAT_SWITCH;
}

void FloatCycleModel::configure(sensors::FloatControlMode controlMode, bool hasCalibratedSpanVol,
                                float calibratedSpanLiters, uint32_t configRevision,
                                uint32_t calibrationRevision, uint16_t minCyclesForReady) {
    minCyclesForReady_ =
        (minCyclesForReady == 0U) ? app_config::PRED_MIN_FLOAT_CYCLES : minCyclesForReady;

    if (meta_.trainingSampleCount > 0U) {
        if (controlMode_ != controlMode) {
            invalidate(ModelInvalidationReason::FLOAT_INSTALL_CHANGED);
        } else if (meta_.configRevision != 0U && configRevision != 0U &&
                   meta_.configRevision != configRevision) {
            invalidate(ModelInvalidationReason::TANK_CONFIG_CHANGED);
        } else if (meta_.calibrationRevision != 0U && calibrationRevision != 0U &&
                   meta_.calibrationRevision != calibrationRevision) {
            invalidate(ModelInvalidationReason::CALIBRATION_CHANGED);
        }
    }

    controlMode_          = controlMode;
    hasCalibratedSpanVol_ = hasCalibratedSpanVol && (calibratedSpanLiters > 1.0f);
    calibratedSpanLiters_ = hasCalibratedSpanVol_ ? calibratedSpanLiters : 0.0f;
    meta_.configRevision      = configRevision;
    meta_.calibrationRevision = calibrationRevision;
}

void FloatCycleModel::reset(ModelInvalidationReason reason) {
    fillDurSec_.reset();
    depletionSec_.reset();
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

void FloatCycleModel::invalidate(ModelInvalidationReason reason) {
    reset(reason);
    meta_.state = ModelState::INVALIDATED;
}

FloatCycleCapabilities FloatCycleModel::getCapabilities() const {
    FloatCycleCapabilities cap{};
    cap.supportsContinuousPercent = false;  // NEVER fabricate % for float switches

    if (controlMode_ == sensors::FloatControlMode::CABLE_HYSTERESIS) {
        cap.supportsFillDuration            = true;
        cap.supportsDepletionInterval       = true;
        cap.supportsRefillFrequency         = true;
        cap.supportsBoundedVolumetricEstimate = hasCalibratedSpanVol_;
    } else if (controlMode_ == sensors::FloatControlMode::FIXED_HIGH_LEVEL) {
        // Fixed high-level stop switch only knows stop events, not low-level start thresholds
        cap.supportsFillDuration            = false;
        cap.supportsDepletionInterval       = false;
        cap.supportsRefillFrequency         = false;
        cap.supportsBoundedVolumetricEstimate = false;
    } else if (controlMode_ == sensors::FloatControlMode::FIXED_LOW_LEVEL) {
        // Fixed low-level switch knows time between demand events, not full-stop duration
        cap.supportsFillDuration            = false;
        cap.supportsDepletionInterval       = true;
        cap.supportsRefillFrequency         = true;
        cap.supportsBoundedVolumetricEstimate = false;
    } else {
        // SUPPLEMENTARY: auxiliary threshold alongside continuous/discrete primary
        cap.supportsFillDuration            = false;
        cap.supportsDepletionInterval       = false;
        cap.supportsRefillFrequency         = false;
        cap.supportsBoundedVolumetricEstimate = false;
    }
    return cap;
}

bool FloatCycleModel::update(const FloatCycleObservation& obs, bool& outWasOutlier) {
    outWasOutlier = false;
    if (!obs.completedNormally || obs.chatteringDetected || obs.durationSec == 0UL) {
        ++meta_.abnormalCount;
        outWasOutlier = true;
        return false;
    }
    if (obs.controlMode != controlMode_) {
        return false;
    }

    const FloatCycleCapabilities cap = getCapabilities();
    if (obs.isFillCycle && !cap.supportsFillDuration) {
        return false;
    }
    if (!obs.isFillCycle && !cap.supportsDepletionInterval) {
        return false;
    }

    OnlineStatistics& target = obs.isFillCycle ? fillDurSec_ : depletionSec_;
    if (!target.update(static_cast<float>(obs.durationSec), outWasOutlier)) {
        meta_.outlierCount = fillDurSec_.outlierCount() + depletionSec_.outlierCount();
        return false;
    }

    if (obs.hasCalibratedSpanVol && obs.calibratedSpanLiters > 1.0f) {
        hasCalibratedSpanVol_ = true;
        calibratedSpanLiters_ = obs.calibratedSpanLiters;
    }

    meta_.trainingSampleCount = fillDurSec_.count() + depletionSec_.count();
    meta_.effectiveSampleCount =
        fillDurSec_.effectiveCount() + depletionSec_.effectiveCount();
    meta_.outlierCount       = fillDurSec_.outlierCount() + depletionSec_.outlierCount();
    meta_.lastTrainingMs     = obs.observedAtMs;
    meta_.modelAgeSec        = 0U;
    meta_.invalidationReason = ModelInvalidationReason::NONE;
    ++meta_.modelRevision;
    refreshState();
    return true;
}

FloatCyclePrediction FloatCycleModel::predict() const {
    FloatCyclePrediction p{};
    if (meta_.state == ModelState::INVALIDATED || meta_.state == ModelState::STATE_DISABLED) {
        return p;
    }

    const FloatCycleCapabilities cap = getCapabilities();

    if (cap.supportsFillDuration && fillDurSec_.count() > 0U) {
        const float exp = (fillDurSec_.count() >= 3U)
                              ? (0.60f * fillDurSec_.ewma() + 0.40f * fillDurSec_.median())
                              : fillDurSec_.mean();
        const float sd  = fmaxf(fillDurSec_.stddev(),
                                exp * ((fillDurSec_.count() < minCyclesForReady_) ? 0.30f : 0.10f));
        p.fillDurationAvailable   = true;
        p.expectedFillDurationSec = exp;
        p.lowerFillDurationSec    = fmaxf(1.0f, exp - 1.96f * sd);
        p.upperFillDurationSec    = exp + 1.96f * sd;
        p.fillSamples             = fillDurSec_.count();
    }

    if (cap.supportsDepletionInterval && depletionSec_.count() > 0U) {
        const float exp = (depletionSec_.count() >= 3U)
                              ? (0.60f * depletionSec_.ewma() + 0.40f * depletionSec_.median())
                              : depletionSec_.mean();
        const float sd  = fmaxf(depletionSec_.stddev(),
                                exp * ((depletionSec_.count() < minCyclesForReady_) ? 0.35f : 0.12f));
        p.depletionIntervalAvailable   = true;
        p.expectedDepletionIntervalSec = exp;
        p.lowerDepletionIntervalSec    = fmaxf(1.0f, exp - 1.96f * sd);
        p.upperDepletionIntervalSec    = exp + 1.96f * sd;
        p.depletionSamples             = depletionSec_.count();
    }

    if (cap.supportsRefillFrequency && p.depletionIntervalAvailable) {
        const float cycleSec =
            p.expectedDepletionIntervalSec +
            (p.fillDurationAvailable ? p.expectedFillDurationSec : 0.0f);
        if (cycleSec > 10.0f) {
            p.refillFrequencyAvailable = true;
            p.expectedCyclesPerDay     = 86400.0f / cycleSec;
        }
    }

    // Bounded volumetric rates ONLY if calibrated switch span volume exists
    if (cap.supportsBoundedVolumetricEstimate && hasCalibratedSpanVol_ &&
        calibratedSpanLiters_ > 1.0f) {
        if (p.fillDurationAvailable && p.expectedFillDurationSec > 1.0f) {
            p.boundedVolumeAvailable = true;
            p.estimatedFillRateLpm   = calibratedSpanLiters_ / (p.expectedFillDurationSec / 60.0f);
        }
        if (p.depletionIntervalAvailable && p.expectedDepletionIntervalSec > 1.0f) {
            p.boundedVolumeAvailable = true;
            p.estimatedDepletionLph  =
                calibratedSpanLiters_ / (p.expectedDepletionIntervalSec / 3600.0f);
        }
    }

    return p;
}

bool FloatCycleModel::isCycleFrequencyIncreasing() const {
    if (depletionSec_.count() < 6U) {
        return false;
    }
    // Decreasing depletion interval => increasing refill cycle frequency
    return (depletionSec_.recentSlope() < -(0.03f * depletionSec_.mean())) &&
           (depletionSec_.ewma() < 0.80f * depletionSec_.mean());
}

void FloatCycleModel::updateAgeAndError(hal::TimeMs nowMs, float normalizedMaePct) {
    if (meta_.lastTrainingMs != 0U && meta_.trainingSampleCount > 0U) {
        meta_.modelAgeSec = (nowMs - meta_.lastTrainingMs) / 1000UL;
    }
    meta_.normalizedMaePct = normalizedMaePct;
    refreshState();
}

void FloatCycleModel::refreshState() {
    if (meta_.state == ModelState::INVALIDATED || meta_.state == ModelState::STATE_DISABLED) {
        meta_.ready = false;
        return;
    }
    const uint32_t primarySamples =
        (controlMode_ == sensors::FloatControlMode::CABLE_HYSTERESIS)
            ? fillDurSec_.count()
            : (fillDurSec_.count() + depletionSec_.count());

    if (primarySamples == 0U && depletionSec_.count() == 0U) {
        meta_.state = ModelState::UNTRAINED;
        meta_.ready = false;
        return;
    }
    if (meta_.modelAgeSec > app_config::PRED_MODEL_STALE_AGE_SEC) {
        meta_.state = ModelState::STALE;
        meta_.ready = false;
        return;
    }
    if (primarySamples < minCyclesForReady_) {
        meta_.state = (primarySamples >= 2U) ? ModelState::LEARNING : ModelState::COLLECTING_DATA;
        meta_.ready = false;
        return;
    }
    if (meta_.normalizedMaePct > app_config::PRED_MAX_READY_NORM_MAE_PCT ||
        fillDurSec_.isDriftDetected()) {
        meta_.state = ModelState::DEGRADED;
        meta_.ready = false;
        return;
    }
    meta_.state = ModelState::READY;
    meta_.ready = true;
}

void FloatCycleModel::restoreFromPersistence(const ModelMetadata& meta,
                                             sensors::FloatControlMode mode, bool hasSpanVol,
                                             float spanLiters, const OnlineStatistics& fillSt,
                                             const OnlineStatistics& deplSt) {
    meta_                 = meta;
    controlMode_          = mode;
    hasCalibratedSpanVol_ = hasSpanVol;
    calibratedSpanLiters_ = spanLiters;
    fillDurSec_           = fillSt;
    depletionSec_         = deplSt;
    refreshState();
}

}  // namespace prediction
}  // namespace tankview
