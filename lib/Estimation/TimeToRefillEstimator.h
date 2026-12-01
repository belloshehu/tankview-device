#ifndef TANKVIEW_TIME_TO_REFILL_ESTIMATOR_H
#define TANKVIEW_TIME_TO_REFILL_ESTIMATOR_H

#include <stdint.h>

#include "ConsumptionModel.h"
#include "FloatCycleModel.h"
#include "SensorTypes.h"
#include "TimeToFullEstimator.h"

namespace tankview {
namespace prediction {

struct TimeToRefillInput {
    sensors::SensorType primarySensor;
    bool                configValid;
    bool                calibrationValid;
    bool                tankVolumeAvailable;
    float               tankCapacityLiters;
    bool                hasCurrentVolume;
    float               currentVolumeLiters;
    float               startThresholdPct;
    bool                wallClockValid;
    uint8_t             hourOfDay;
    bool                isWeekend;
    bool                floatSinceLastFillKnown;
    uint32_t            elapsedSinceLastFillSec;
};

struct TimeToRefillResult {
    bool                        available;
    float                       expectedSec;
    float                       lowerBoundSec;
    float                       upperBoundSec;
    bool                        usedTimeOfDayPattern;
    uint32_t                    supportingModelRevision;
    PredictionUnavailableReason unavailableReason;
};

// Time-to-Refill Predictor (Phase 7 Section 20).
// Always returns a bounded prediction interval rather than a falsely precise timestamp,
// and never claims guaranteed water availability.
class TimeToRefillEstimator {
public:
    static TimeToRefillResult compute(const TimeToRefillInput& in,
                                      const ConsumptionModel& consModel,
                                      const FloatCycleModel& floatModel);
};

}  // namespace prediction
}  // namespace tankview

#endif  // TANKVIEW_TIME_TO_REFILL_ESTIMATOR_H
