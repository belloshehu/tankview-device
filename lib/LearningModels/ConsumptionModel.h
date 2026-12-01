#ifndef TANKVIEW_CONSUMPTION_MODEL_H
#define TANKVIEW_CONSUMPTION_MODEL_H

#include <stdint.h>

#include "HalTypes.h"
#include "ModelTypes.h"
#include "OnlineStatistics.h"
#include "SensorTypes.h"
#include "app_config.h"

namespace tankview {
namespace prediction {

struct TimeBucketSummary {
    uint16_t sampleCount;
    float    ewmaLitersPerHour;
    float    meanLitersPerHour;
    float    m2;

    float stddev() const;
    void reset();
    void update(float lph, float alpha);
};

struct ConsumptionObservationInput {
    sensors::SensorType sensorType;
    uint32_t            observationDurationSec;
    bool                hasVolumeDropLiters;
    float               observedNetVolumeDropLiters;
    bool                hasLevelDropPct;
    float               observedNetLevelDropPct;
    bool                wallClockValid;
    uint8_t             hourOfDay;  // 0..23 when wallClockValid
    bool                isWeekend;
    bool                pumpVerifiedOff;
    uint32_t            configRevision;
    uint32_t            calibrationRevision;
    hal::TimeMs         observedAtMs;
};

struct NetDepletionEstimate {
    bool     available;
    bool     volumetricAvailable;  // true ONLY when calibrated tank volume exists
    float    nominalLitersPerHour;
    float    lowerLitersPerHour;
    float    upperLitersPerHour;
    float    nominalPctPerHour;
    bool     usedTimeOfDayBucket;
    bool     dailyEstimateAvailable;
    float    estimatedDailyNetDepletionLiters;
    bool     isVerifiedHouseholdConsumption;  // Always false without outlet flow meter!
    uint32_t supportingSamples;
};

// Adaptive Net Tank-Depletion Model with Optional Time-of-Day Buckets (Phase 7 Section 15 & 16).
// Uses compact 24h x 2 (weekday/weekend) statistical buckets ONLY when wall-clock time is synced;
// seamlessly falls back to the general depletion rate when buckets are sparse or time is unsynced.
class ConsumptionModel {
public:
    static constexpr size_t kHoursPerDay  = app_config::PRED_TIME_BUCKETS_PER_DAY;
    static constexpr size_t kDayTypes     = 2U;  // 0 = weekday, 1 = weekend
    static constexpr uint16_t kMinBucketSamples = 3U;

    explicit ConsumptionModel(uint16_t minObsForReady = app_config::PRED_MIN_CONSUMPTION_OBS);

    void configure(sensors::SensorType sensorType, uint32_t configRevision,
                   uint32_t calibrationRevision, uint16_t minObsForReady);
    void reset(ModelInvalidationReason reason = ModelInvalidationReason::MANUAL_RESET);
    void invalidate(ModelInvalidationReason reason);

    bool update(const ConsumptionObservationInput& obs, bool& outWasOutlier);

    NetDepletionEstimate estimate(bool wallClockValid, uint8_t hourOfDay, bool isWeekend) const;

    void updateAgeAndError(hal::TimeMs nowMs, float normalizedMaePct);
    const ModelMetadata& getMetadata() const { return meta_; }
    const OnlineStatistics& getGeneralLphStats() const { return generalLph_; }
    const OnlineStatistics& getGeneralPctPerHourStats() const { return generalPctPerHr_; }
    const TimeBucketSummary& getBucket(uint8_t dayType, uint8_t hour) const {
        return buckets_[dayType < kDayTypes ? dayType : 0U][hour < kHoursPerDay ? hour : 0U];
    }

    void restoreFromPersistence(const ModelMetadata& meta, const OnlineStatistics& lphSt,
                                const OnlineStatistics& pctSt,
                                const TimeBucketSummary buckets[kDayTypes][kHoursPerDay]);

private:
    void refreshState();

    uint16_t          minObsForReady_;
    ModelMetadata     meta_;
    OnlineStatistics  generalLph_;
    OnlineStatistics  generalPctPerHr_;
    TimeBucketSummary buckets_[kDayTypes][kHoursPerDay];
};

}  // namespace prediction
}  // namespace tankview

#endif  // TANKVIEW_CONSUMPTION_MODEL_H
