#ifndef TANKVIEW_TIME_TO_FULL_ESTIMATOR_H
#define TANKVIEW_TIME_TO_FULL_ESTIMATOR_H

#include <stdint.h>

#include "FillingDurationModel.h"
#include "FillingRateModel.h"
#include "FloatCycleModel.h"
#include "SensorTypes.h"

namespace tankview {
namespace prediction {

enum class PredictionUnavailableReason : uint8_t {
    NONE = 0,
    COLD_START_INSUFFICIENT_DATA,
    MODEL_NOT_READY,
    MODEL_STALE,
    MODEL_INVALIDATED,
    CALIBRATION_MISSING,
    CONFIG_INVALID,
    CURRENT_LEVEL_UNAVAILABLE,
    FILL_RATE_UNAVAILABLE,
    DEPLETION_RATE_UNAVAILABLE,
    EXCESSIVE_UNCERTAINTY,
    UNSUPPORTED_FOR_FLOAT_ROLE,
    WALL_CLOCK_UNSYNCED
};

inline const char* unavailableReasonToStr(PredictionUnavailableReason r) {
    switch (r) {
        case PredictionUnavailableReason::NONE:
            return "OK";
        case PredictionUnavailableReason::COLD_START_INSUFFICIENT_DATA:
            return "COLLECTING";
        case PredictionUnavailableReason::MODEL_NOT_READY:
            return "NOT_READY";
        case PredictionUnavailableReason::MODEL_STALE:
            return "STALE";
        case PredictionUnavailableReason::MODEL_INVALIDATED:
            return "INVALIDATED";
        case PredictionUnavailableReason::CALIBRATION_MISSING:
            return "NO_CALIB";
        case PredictionUnavailableReason::CONFIG_INVALID:
            return "BAD_CFG";
        case PredictionUnavailableReason::CURRENT_LEVEL_UNAVAILABLE:
            return "NO_LEVEL";
        case PredictionUnavailableReason::FILL_RATE_UNAVAILABLE:
            return "NO_FILL_RATE";
        case PredictionUnavailableReason::DEPLETION_RATE_UNAVAILABLE:
            return "NO_DEPL_RATE";
        case PredictionUnavailableReason::EXCESSIVE_UNCERTAINTY:
            return "HIGH_UNCERT";
        case PredictionUnavailableReason::UNSUPPORTED_FOR_FLOAT_ROLE:
            return "FLOAT_ROLE";
        case PredictionUnavailableReason::WALL_CLOCK_UNSYNCED:
            return "TIME_UNSYNC";
        default:
            return "UNAVAIL";
    }
}

struct TimeToFullInput {
    sensors::SensorType primarySensor;
    bool                configValid;
    bool                calibrationValid;
    bool                tankVolumeAvailable;
    float               tankCapacityLiters;
    bool                hasCurrentVolume;
    float               currentVolumeLiters;
    float               targetLevelPct;
    bool                pumpCurrentlyRunning;
    uint32_t            elapsedCurrentRunSec;
    bool                floatCycleStartKnown;
};

struct TimeToFullResult {
    bool                        available;
    float                       expectedDurationSec;
    float                       lowerDurationSec;
    float                       upperDurationSec;
    float                       targetLevelPct;
    uint32_t                    supportingModelRevision;
    PredictionUnavailableReason unavailableReason;
    bool                        isSafetyAuthorizedRuntime;  // ALWAYS false!
};

// Time-to-Full Predictor (Phase 7 Section 19).
// Volumetric mode: Remaining target volume / Estimated net filling rate (with lower/upper bounds).
// Float-only mode: Remaining expected cycle duration ONLY when cycle start condition is known.
class TimeToFullEstimator {
public:
    static TimeToFullResult compute(const TimeToFullInput& in,
                                    const FillingRateModel& rateModel,
                                    const FillingDurationModel& durationModel,
                                    const FloatCycleModel& floatModel);
};

}  // namespace prediction
}  // namespace tankview

#endif  // TANKVIEW_TIME_TO_FULL_ESTIMATOR_H
