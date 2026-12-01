#ifndef TANKVIEW_WATER_LEVEL_ESTIMATOR_H
#define TANKVIEW_WATER_LEVEL_ESTIMATOR_H

#include <stdint.h>

#include "HalTypes.h"
#include "SensorTypes.h"
#include "app_config.h"

namespace tankview {
namespace prediction {

enum class EstimationSource : uint8_t {
    UNKNOWN = 0,
    MEASURED,
    ESTIMATED_WATER_BALANCE,
    ESTIMATED_FLOAT_CYCLE,
    SIMULATED
};

inline const char* estimationSourceToStr(EstimationSource s) {
    switch (s) {
        case EstimationSource::MEASURED:
            return "MEASURED";
        case EstimationSource::ESTIMATED_WATER_BALANCE:
            return "ESTIMATED";
        case EstimationSource::ESTIMATED_FLOAT_CYCLE:
            return "EST_CYCLE";
        case EstimationSource::SIMULATED:
            return "SIMULATED";
        case EstimationSource::UNKNOWN:
        default:
            return "UNKNOWN";
    }
}

struct WaterLevelEstimate {
    bool             available;
    bool             levelPctAvailable;
    bool             volumeAvailable;
    EstimationSource source;
    float            estimatedVolumeLiters;
    float            lowerVolumeLiters;
    float            upperVolumeLiters;
    float            estimatedLevelPct;
    float            lowerLevelPct;
    float            upperLevelPct;
    float            uncertaintyHalfWidthPct;
    uint32_t         estimateAgeSec;
    uint32_t         modelRevision;
    bool             unknownDueToExcessiveUncertainty;
    bool             floatCycleStateOnly;
    bool             pumpOperationUnverified;
};

struct ReconciliationResult {
    bool  reconciled;
    float levelResidualPct;     // measured - estimated
    float volumeResidualLiters; // measured - estimated
    bool  withinPredictedBounds;
    bool  retrainingSuggested;
};

// Water-Balance Water-Level Estimator & Sensor Recovery Reconciler (Phase 7 Sections 17 & 18).
// - Maintains bounded estimates when direct measurements temporarily fail.
// - Never clamps an impossible estimate and presents it as reliable; transitions to UNKNOWN
//   when uncertainty exceeds ceiling or estimate age exceeds limit.
// - On sensor recovery, ALWAYS gives precedence to the trusted physical measurement, computes
//   residuals, and NEVER marks a physical sensor faulty solely for disagreeing with a prediction.
class WaterLevelEstimator {
public:
    WaterLevelEstimator();

    void reset();

    // Anchor estimator to a fresh, trusted physical sensor measurement.
    // Returns reconciliation stats if a prior active estimate existed.
    ReconciliationResult anchorOrReconcileMeasured(float measuredLevelPct, bool hasVolume,
                                                   float measuredVolumeLiters,
                                                   float tankCapacityLiters,
                                                   float sensorUncertaintyPct,
                                                   bool isFloatOnly, hal::TimeMs nowMs);

    // Propagate bounded water-balance estimate forward when direct sensor is unavailable.
    void stepEstimate(hal::TimeMs nowMs, bool pumpCommandedOn, bool pumpVerifiedRunning,
                      bool hasFillRate, float fillRateLpm, float fillRateLowerLpm,
                      float fillRateUpperLpm, bool hasDepletionRate, float depletionLph,
                      float depletionLowerLph, float depletionUpperLph,
                      uint32_t modelRevision, bool unexpectedCondition);

    // Invalidate current estimate after power outage with unknown elapsed duration (Section 28).
    void invalidateAfterPowerOutage();

    const WaterLevelEstimate& getEstimate() const { return estimate_; }
    bool hasTrustedAnchor() const { return hasAnchor_; }
    hal::TimeMs getLastAnchorMs() const { return lastAnchorMs_; }
    float getLastAnchoredLevelPct() const { return anchorLevelPct_; }
    float getLastAnchoredVolumeLiters() const { return anchorVolumeLiters_; }

private:
    bool               hasAnchor_;
    bool               anchorIsFloatOnly_;
    bool               anchorHasVolume_;
    float              anchorLevelPct_;
    float              anchorVolumeLiters_;
    float              tankCapacityLiters_;
    float              anchorUncertaintyPct_;
    hal::TimeMs        lastAnchorMs_;
    hal::TimeMs        lastStepMs_;
    WaterLevelEstimate estimate_;
};

}  // namespace prediction
}  // namespace tankview

#endif  // TANKVIEW_WATER_LEVEL_ESTIMATOR_H
