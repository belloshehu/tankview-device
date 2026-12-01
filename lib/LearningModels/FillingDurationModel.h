#ifndef TANKVIEW_FILLING_DURATION_MODEL_H
#define TANKVIEW_FILLING_DURATION_MODEL_H

#include <stdint.h>

#include "HalTypes.h"
#include "ModelTypes.h"
#include "OnlineStatistics.h"
#include "SensorTypes.h"
#include "app_config.h"

namespace tankview {
namespace prediction {

struct DurationObservation {
    uint32_t                 durationSec;
    sensors::SensorType      sensorType;
    sensors::FloatControlMode floatMode;
    bool                     hasStartLevel;
    float                    startLevelPct;
    bool                     hasTargetLevel;
    float                    targetLevelPct;
    uint32_t                 configRevision;
    uint32_t                 calibrationRevision;
    hal::TimeMs              observedAtMs;
};

struct DurationPrediction {
    bool     available;
    float    expectedSec;
    float    lowerBoundSec;
    float    upperBoundSec;
    float    stddevSec;
    uint32_t supportingSamples;
    uint8_t  groupBucketId;
};

// Adaptive online filling-duration model (Phase 7 Section 12).
// Groups comparable sessions by sensor type and starting/target level band (or float arrangement)
// so fundamentally different fill cycles are not mixed blindly.
class FillingDurationModel {
public:
    static constexpr size_t kMaxGroups = 4U;

    explicit FillingDurationModel(uint16_t minSamplesForReady = app_config::PRED_MIN_VALID_SESSIONS);

    void configure(sensors::SensorType sensorType, uint32_t configRevision,
                   uint32_t calibrationRevision, uint16_t minSamplesForReady);

    void reset(ModelInvalidationReason reason = ModelInvalidationReason::MANUAL_RESET);
    void invalidate(ModelInvalidationReason reason);

    // Returns true if observation was accepted into model statistics (false if outlier/invalid).
    bool update(const DurationObservation& obs, bool& outWasOutlier);
    void recordAbnormalSession();

    DurationPrediction predict(bool hasStartLevel, float startLevelPct,
                               bool hasTargetLevel, float targetLevelPct) const;

    void updateAgeAndError(hal::TimeMs nowMs, float normalizedMaePct);
    const ModelMetadata& getMetadata() const { return meta_; }
    const OnlineStatistics& getGlobalStats() const { return globalStats_; }
    const OnlineStatistics& getGroupStats(size_t idx) const {
        return groups_[(idx < kMaxGroups) ? idx : 0U];
    }
    bool isDriftDetected() const { return globalStats_.isDriftDetected(); }
    float recentDurationSlopeSecPerCycle() const { return globalStats_.recentSlope(); }

    // Persistence helpers
    void restoreFromPersistence(const ModelMetadata& meta, const OnlineStatistics& globalSt,
                                const OnlineStatistics* groupArr, size_t groupCount);

private:
    uint8_t resolveGroupBucket(bool hasStartLevel, float startLevelPct,
                               bool hasTargetLevel, float targetLevelPct) const;
    void refreshState();

    uint16_t         minSamplesForReady_;
    ModelMetadata    meta_;
    OnlineStatistics globalStats_;
    OnlineStatistics groups_[kMaxGroups];  // 0: full/low-start, 1: mid-start, 2: top-off, 3: float/generic
};

}  // namespace prediction
}  // namespace tankview

#endif  // TANKVIEW_FILLING_DURATION_MODEL_H
