#include "TimeToFullEstimator.h"

#include <math.h>

namespace tankview {
namespace prediction {

TimeToFullResult TimeToFullEstimator::compute(const TimeToFullInput& in,
                                              const FillingRateModel& rateModel,
                                              const FillingDurationModel& durationModel,
                                              const FloatCycleModel& floatModel) {
    TimeToFullResult r{};
    r.available                 = false;
    r.targetLevelPct            = in.targetLevelPct;
    r.isSafetyAuthorizedRuntime = false;  // Expected duration is NEVER safety-authorized runtime

    if (!in.configValid) {
        r.unavailableReason = PredictionUnavailableReason::CONFIG_INVALID;
        return r;
    }

    // Branch 1: Factory-default Float Switch (timing-only unless calibrated span volume)
    if (in.primarySensor == sensors::SensorType::FLOAT_SWITCH) {
        const FloatCycleCapabilities cap = floatModel.getCapabilities();
        if (!cap.supportsFillDuration) {
            r.unavailableReason = PredictionUnavailableReason::UNSUPPORTED_FOR_FLOAT_ROLE;
            return r;
        }
        const ModelMetadata& fm = floatModel.getMetadata();
        if (fm.state == ModelState::INVALIDATED) {
            r.unavailableReason = PredictionUnavailableReason::MODEL_INVALIDATED;
            return r;
        }
        if (fm.state == ModelState::STALE) {
            r.unavailableReason = PredictionUnavailableReason::MODEL_STALE;
            return r;
        }
        if (!in.floatCycleStartKnown) {
            r.unavailableReason = PredictionUnavailableReason::CURRENT_LEVEL_UNAVAILABLE;
            return r;
        }
        const FloatCyclePrediction fp = floatModel.predict();
        if (!fp.fillDurationAvailable) {
            r.unavailableReason = PredictionUnavailableReason::COLD_START_INSUFFICIENT_DATA;
            return r;
        }
        const float elapsed   = in.pumpCurrentlyRunning
                                    ? static_cast<float>(in.elapsedCurrentRunSec)
                                    : 0.0f;
        r.available               = true;
        r.expectedDurationSec     = fmaxf(0.0f, fp.expectedFillDurationSec - elapsed);
        r.lowerDurationSec        = fmaxf(0.0f, fp.lowerFillDurationSec - elapsed);
        r.upperDurationSec        = fmaxf(r.expectedDurationSec, fp.upperFillDurationSec - elapsed);
        r.supportingModelRevision = fm.modelRevision;
        r.unavailableReason       = PredictionUnavailableReason::NONE;
        return r;
    }

    // Branch 2: Calibrated Pressure or Resistive Reed (volumetric)
    if (!in.calibrationValid || !in.tankVolumeAvailable || in.tankCapacityLiters <= 1.0f) {
        r.unavailableReason = PredictionUnavailableReason::CALIBRATION_MISSING;
        return r;
    }
    if (!in.hasCurrentVolume) {
        r.unavailableReason = PredictionUnavailableReason::CURRENT_LEVEL_UNAVAILABLE;
        return r;
    }

    const ModelMetadata& rm = rateModel.getMetadata();
    if (rm.state == ModelState::INVALIDATED) {
        r.unavailableReason = PredictionUnavailableReason::MODEL_INVALIDATED;
        return r;
    }
    if (rm.state == ModelState::STALE) {
        r.unavailableReason = PredictionUnavailableReason::MODEL_STALE;
        return r;
    }

    const NetFillingRateEstimate rate = rateModel.estimate();
    if (!rate.available || rate.nominalLitersPerMin < 0.1f) {
        // Fallback to compatible FillingDurationModel if rate not yet available
        const DurationPrediction dp = durationModel.predict(false, 0.0f, true, in.targetLevelPct);
        if (!dp.available) {
            r.unavailableReason = PredictionUnavailableReason::FILL_RATE_UNAVAILABLE;
            return r;
        }
        const float elapsed       = in.pumpCurrentlyRunning
                                        ? static_cast<float>(in.elapsedCurrentRunSec)
                                        : 0.0f;
        r.available               = true;
        r.expectedDurationSec     = fmaxf(0.0f, dp.expectedSec - elapsed);
        r.lowerDurationSec        = fmaxf(0.0f, dp.lowerBoundSec - elapsed);
        r.upperDurationSec        = fmaxf(r.expectedDurationSec, dp.upperBoundSec - elapsed);
        r.supportingModelRevision = durationModel.getMetadata().modelRevision;
        r.unavailableReason       = PredictionUnavailableReason::NONE;
        return r;
    }

    // Reject if filling rate uncertainty is excessively wide (upper > 3x lower)
    if (rate.lowerLitersPerMin <= 0.05f ||
        (rate.upperLitersPerMin / rate.lowerLitersPerMin) > 3.5f) {
        r.unavailableReason = PredictionUnavailableReason::EXCESSIVE_UNCERTAINTY;
        return r;
    }

    const float targetVolL = (in.targetLevelPct / 100.0f) * in.tankCapacityLiters;
    const float remVolL    = fmaxf(0.0f, targetVolL - in.currentVolumeLiters);

    r.available               = true;
    r.expectedDurationSec     = (remVolL / rate.nominalLitersPerMin) * 60.0f;
    r.lowerDurationSec        = (remVolL / rate.upperLitersPerMin) * 60.0f;
    r.upperDurationSec        = (remVolL / rate.lowerLitersPerMin) * 60.0f;
    r.supportingModelRevision = rm.modelRevision;
    r.unavailableReason       = PredictionUnavailableReason::NONE;
    return r;
}

}  // namespace prediction
}  // namespace tankview
