#ifndef TANKVIEW_FILLING_RATE_MODEL_H
#define TANKVIEW_FILLING_RATE_MODEL_H

#include <stdint.h>

#include "HalTypes.h"
#include "ModelTypes.h"
#include "OnlineStatistics.h"
#include "SensorTypes.h"
#include "app_config.h"

namespace tankview {
namespace prediction {

struct FillingRateObservation {
    sensors::SensorType sensorType;
    uint32_t            durationSec;
    float               observedVolumeIncreaseLiters;
    // Interval bounds (populated for discrete reed sensors or continuous sensor uncertainty)
    bool                hasIntervalBounds;
    float               minVolumeIncreaseLiters;
    float               maxVolumeIncreaseLiters;
    float               measurementUncertaintyPct;
    bool                tankGeometryValid;
    bool                calibrationValid;
    uint32_t            configRevision;
    uint32_t            calibrationRevision;
    hal::TimeMs         observedAtMs;
};

struct NetFillingRateEstimate {
    bool     available;
    float    nominalLitersPerMin;
    float    lowerLitersPerMin;
    float    upperLitersPerMin;
    float    stddevLitersPerMin;
    uint32_t supportingSamples;
    bool     isDiscreteIntervalBased;
    bool     isVerifiedPumpFlow;  // Always false without independent flow meter!
};

// Net Tank Filling Rate Model (Phase 7 Section 13).
// Estimates Net Filling Rate = Observed Tank Volume Increase / Observation Duration.
// Explicitly distinguishes net tank filling rate from true pump discharge flow.
// Supports both calibrated continuous pressure sensors and interval-bounded resistive reed sensors.
class FillingRateModel {
public:
    static constexpr float kMinPlausibleRateLpm = 0.25f;
    static constexpr float kMaxPlausibleRateLpm = 500.0f;

    explicit FillingRateModel(uint16_t minSamplesForReady = app_config::PRED_MIN_VALID_SESSIONS);

    void configure(sensors::SensorType sensorType, uint32_t configRevision,
                   uint32_t calibrationRevision, uint16_t minSamplesForReady);
    void reset(ModelInvalidationReason reason = ModelInvalidationReason::MANUAL_RESET);
    void invalidate(ModelInvalidationReason reason);

    bool update(const FillingRateObservation& obs, bool& outWasOutlier);
    NetFillingRateEstimate estimate() const;

    void updateAgeAndError(hal::TimeMs nowMs, float normalizedMaePct);
    const ModelMetadata& getMetadata() const { return meta_; }
    const OnlineStatistics& getNominalStats() const { return nominalLpm_; }
    const OnlineStatistics& getLowerStats() const { return lowerLpm_; }
    const OnlineStatistics& getUpperStats() const { return upperLpm_; }
    bool isDecliningTrend() const;

    void restoreFromPersistence(const ModelMetadata& meta, const OnlineStatistics& nom,
                                const OnlineStatistics& low, const OnlineStatistics& high);

private:
    void refreshState();

    uint16_t         minSamplesForReady_;
    ModelMetadata    meta_;
    OnlineStatistics nominalLpm_;
    OnlineStatistics lowerLpm_;
    OnlineStatistics upperLpm_;
    bool             discreteBased_;
};

}  // namespace prediction
}  // namespace tankview

#endif  // TANKVIEW_FILLING_RATE_MODEL_H
