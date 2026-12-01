#ifndef TANKVIEW_PREDICTION_TELEMETRY_H
#define TANKVIEW_PREDICTION_TELEMETRY_H

#include <stdint.h>

#include "ModelTypes.h"
#include "PredictionConfidence.h"
#include "PredictionEvaluator.h"
#include "PredictionRecommendation.h"
#include "PredictiveSafetyInterface.h"
#include "TimeToFullEstimator.h"
#include "WaterLevelEstimator.h"

namespace tankview {
namespace prediction {

// Lightweight evidence-backed anomaly indicators preparing Phase 16 predictive maintenance
// without diagnosing specific pump mechanical failures without sufficient evidence (Section 30).
struct PredictiveAnomalyFlags {
    bool  increasingFillingDuration;
    bool  decliningNetFillRate;
    bool  increasingCycleFrequency;
    bool  repeatedAbnormalSessions;
    bool  increasingPredictionError;
    bool  modelDriftDetected;
    float durationTrendSecPerCycle;
    float fillRateTrendLpmPerCycle;
};

// Immutable read-only telemetry snapshot for GLCD, future Web Dashboard, BLE & Mobile App (Section 32).
struct PredictionTelemetrySnapshot {
    bool                              engineInitialized;
    bool                              predictivePhysicalActivationAllowed;  // ALWAYS false in prod
    sensors::SensorType               activeSensorType;
    uint32_t                          configRevision;
    uint32_t                          calibrationRevision;

    ModelState                        overallState;
    ModelState                        durationModelState;
    ModelState                        rateModelState;
    ModelState                        floatModelState;
    ModelState                        consumptionModelState;

    uint32_t                          completedLearningSamples;
    uint32_t                          minRequiredSamples;
    uint32_t                          modelRevision;
    uint32_t                          modelAgeSec;
    ModelInvalidationReason           invalidationReason;

    bool                              avgFillDurationAvailable;
    float                             avgFillDurationSec;
    bool                              expectedFillDurationAvailable;
    float                             expectedFillDurationSec;
    float                             expectedFillLowerSec;
    float                             expectedFillUpperSec;

    bool                              netFillRateAvailable;
    float                             netFillRateLpm;
    float                             netFillRateLowerLpm;
    float                             netFillRateUpperLpm;

    bool                              netDepletionRateAvailable;
    float                             netDepletionLph;
    bool                              usedTimeOfDayBucket;

    EstimationSource                  levelSource;
    bool                              estimatedLevelAvailable;
    float                             estimatedLevelPct;
    float                             estimatedLevelLowerPct;
    float                             estimatedLevelUpperPct;
    float                             estimatedVolumeLiters;
    uint32_t                          estimateAgeSec;

    bool                              timeToFullAvailable;
    float                             timeToFullSec;
    float                             timeToFullLowerSec;
    float                             timeToFullUpperSec;

    bool                              timeToRefillAvailable;
    float                             timeToRefillSec;
    float                             timeToRefillLowerSec;
    float                             timeToRefillUpperSec;

    ConfidenceLevel                   confidenceLevel;
    float                             confidenceScorePct;
    PredictionUnavailableReason       unavailableReason;
    PredictionErrorSummary            errorSummary;
    PredictiveAnomalyFlags            anomalies;

    PredictiveRecommendationRecord    latestRecommendation;
    bool                              predictiveOperationAvailable;
    safety::PredictiveRejectionReason predictiveRejectionReason;

    uint32_t                          lastComputeDurationUs;
    uint32_t                          lastTrainingDurationUs;
    uint32_t                          snapshotSequence;
};

}  // namespace prediction
}  // namespace tankview

#endif  // TANKVIEW_PREDICTION_TELEMETRY_H
