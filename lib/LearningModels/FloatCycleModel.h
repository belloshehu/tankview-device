#ifndef TANKVIEW_FLOAT_CYCLE_MODEL_H
#define TANKVIEW_FLOAT_CYCLE_MODEL_H

#include <stdint.h>

#include "HalTypes.h"
#include "ModelTypes.h"
#include "OnlineStatistics.h"
#include "SensorTypes.h"
#include "app_config.h"

namespace tankview {
namespace prediction {

struct FloatCycleObservation {
    sensors::FloatControlMode controlMode;
    bool                      isFillCycle;          // true = fill duration; false = depletion interval
    uint32_t                  durationSec;
    bool                      hasCalibratedSpanVol; // true ONLY when both switch volumes are known
    float                     calibratedSpanLiters;
    bool                      completedNormally;
    bool                      chatteringDetected;
    uint32_t                  configRevision;
    uint32_t                  calibrationRevision;
    hal::TimeMs               observedAtMs;
};

struct FloatCycleCapabilities {
    bool supportsFillDuration;
    bool supportsDepletionInterval;
    bool supportsRefillFrequency;
    bool supportsBoundedVolumetricEstimate;  // ONLY true when calibrated switching volumes exist!
    bool supportsContinuousPercent;          // ALWAYS false for float-only installations!
};

struct FloatCyclePrediction {
    bool     fillDurationAvailable;
    float    expectedFillDurationSec;
    float    lowerFillDurationSec;
    float    upperFillDurationSec;

    bool     depletionIntervalAvailable;
    float    expectedDepletionIntervalSec;
    float    lowerDepletionIntervalSec;
    float    upperDepletionIntervalSec;

    bool     refillFrequencyAvailable;
    float    expectedCyclesPerDay;

    bool     boundedVolumeAvailable;
    float    estimatedFillRateLpm;
    float    estimatedDepletionLph;

    uint32_t fillSamples;
    uint32_t depletionSamples;
};

// First-class Factory-Default Float Switch Learning Model (Phase 7 Section 14).
// Learns verified fill-cycle durations, depletion intervals, and refill frequency while
// strictly respecting installation roles and NEVER fabricating continuous % or uncalibrated liters.
class FloatCycleModel {
public:
    explicit FloatCycleModel(uint16_t minCyclesForReady = app_config::PRED_MIN_FLOAT_CYCLES);

    void configure(sensors::FloatControlMode controlMode, bool hasCalibratedSpanVol,
                   float calibratedSpanLiters, uint32_t configRevision,
                   uint32_t calibrationRevision, uint16_t minCyclesForReady);

    void reset(ModelInvalidationReason reason = ModelInvalidationReason::MANUAL_RESET);
    void invalidate(ModelInvalidationReason reason);

    bool update(const FloatCycleObservation& obs, bool& outWasOutlier);

    FloatCycleCapabilities getCapabilities() const;
    FloatCyclePrediction predict() const;
    bool isCycleFrequencyIncreasing() const;

    void updateAgeAndError(hal::TimeMs nowMs, float normalizedMaePct);
    const ModelMetadata& getMetadata() const { return meta_; }
    const OnlineStatistics& getFillDurationStats() const { return fillDurSec_; }
    const OnlineStatistics& getDepletionIntervalStats() const { return depletionSec_; }

    void restoreFromPersistence(const ModelMetadata& meta, sensors::FloatControlMode mode,
                                bool hasSpanVol, float spanLiters,
                                const OnlineStatistics& fillSt, const OnlineStatistics& deplSt);

private:
    void refreshState();

    uint16_t                  minCyclesForReady_;
    sensors::FloatControlMode controlMode_;
    bool                      hasCalibratedSpanVol_;
    float                     calibratedSpanLiters_;
    ModelMetadata             meta_;
    OnlineStatistics          fillDurSec_;
    OnlineStatistics          depletionSec_;
};

}  // namespace prediction
}  // namespace tankview

#endif  // TANKVIEW_FLOAT_CYCLE_MODEL_H
