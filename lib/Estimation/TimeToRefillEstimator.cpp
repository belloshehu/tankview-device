#include "TimeToRefillEstimator.h"

#include <math.h>

namespace tankview {
namespace prediction {

TimeToRefillResult TimeToRefillEstimator::compute(const TimeToRefillInput& in,
                                                  const ConsumptionModel& consModel,
                                                  const FloatCycleModel& floatModel) {
    TimeToRefillResult r{};
    r.available = false;

    if (!in.configValid) {
        r.unavailableReason = PredictionUnavailableReason::CONFIG_INVALID;
        return r;
    }

    // Float switch installations: interval until next fill request from compatible cycle history
    if (in.primarySensor == sensors::SensorType::FLOAT_SWITCH) {
        const FloatCycleCapabilities cap = floatModel.getCapabilities();
        if (!cap.supportsDepletionInterval) {
            r.unavailableReason = PredictionUnavailableReason::UNSUPPORTED_FOR_FLOAT_ROLE;
            return r;
        }
        const FloatCyclePrediction fp = floatModel.predict();
        if (!fp.depletionIntervalAvailable) {
            r.unavailableReason = PredictionUnavailableReason::COLD_START_INSUFFICIENT_DATA;
            return r;
        }
        const float elapsed       = in.floatSinceLastFillKnown
                                        ? static_cast<float>(in.elapsedSinceLastFillSec)
                                        : 0.0f;
        r.available               = true;
        r.expectedSec             = fmaxf(0.0f, fp.expectedDepletionIntervalSec - elapsed);
        r.lowerBoundSec           = fmaxf(0.0f, fp.lowerDepletionIntervalSec - elapsed);
        r.upperBoundSec           = fmaxf(r.expectedSec, fp.upperDepletionIntervalSec - elapsed);
        r.supportingModelRevision = floatModel.getMetadata().modelRevision;
        r.unavailableReason       = PredictionUnavailableReason::NONE;
        return r;
    }

    if (!in.calibrationValid || !in.tankVolumeAvailable || in.tankCapacityLiters <= 1.0f) {
        r.unavailableReason = PredictionUnavailableReason::CALIBRATION_MISSING;
        return r;
    }
    if (!in.hasCurrentVolume) {
        r.unavailableReason = PredictionUnavailableReason::CURRENT_LEVEL_UNAVAILABLE;
        return r;
    }

    const NetDepletionEstimate dep =
        consModel.estimate(in.wallClockValid, in.hourOfDay, in.isWeekend);
    if (!dep.available || !dep.volumetricAvailable || dep.nominalLitersPerHour <= 0.05f) {
        r.unavailableReason = PredictionUnavailableReason::DEPLETION_RATE_UNAVAILABLE;
        return r;
    }

    const float startVolL = (in.startThresholdPct / 100.0f) * in.tankCapacityLiters;
    const float aboveL    = fmaxf(0.0f, in.currentVolumeLiters - startVolL);
    const float loRate    = fmaxf(0.05f, dep.lowerLitersPerHour);
    const float hiRate    = fmaxf(dep.nominalLitersPerHour, dep.upperLitersPerHour);

    r.available               = true;
    r.expectedSec             = (aboveL / dep.nominalLitersPerHour) * 3600.0f;
    r.lowerBoundSec           = (aboveL / hiRate) * 3600.0f;
    r.upperBoundSec           = (aboveL / loRate) * 3600.0f;
    r.usedTimeOfDayPattern    = dep.usedTimeOfDayBucket;
    r.supportingModelRevision = consModel.getMetadata().modelRevision;
    r.unavailableReason       = PredictionUnavailableReason::NONE;
    return r;
}

}  // namespace prediction
}  // namespace tankview
