#ifndef TANKVIEW_PREDICTION_EVALUATOR_H
#define TANKVIEW_PREDICTION_EVALUATOR_H

#include <stdint.h>

namespace tankview {
namespace prediction {

struct ErrorAccumulator {
    uint32_t evaluatedCount;
    uint32_t withinIntervalCount;
    double   sumAbsError;
    double   sumSquaredError;
    double   sumSignedError;
    double   sumAbsActual;

    void reset();
    void record(float predicted, float actual, float lowerBound, float upperBound);

    float mae() const;
    float rmse() const;
    float meanSignedError() const;
    float normalizedMaePct() const;  // MAE / mean(|actual|) * 100
    float intervalCoveragePct() const;
};

struct PredictionErrorSummary {
    uint32_t durationEvaluatedCount;
    float    durationMaeSec;
    float    durationRmseSec;
    float    durationMeanSignedErrSec;
    float    durationNormalizedMaePct;
    float    durationIntervalCoveragePct;

    uint32_t levelEvaluatedCount;
    float    levelMaePct;
    float    levelRmsePct;
    float    levelMeanSignedErrPct;
    float    levelIntervalCoveragePct;

    uint32_t volumeEvaluatedCount;
    float    volumeMaeLiters;
    float    volumeRmseLiters;

    bool     errorIncreasingTrend;
};

// Strict chronological (walk-forward) prediction evaluator (Phase 7 Section 23).
// Evaluates predictions ONLY against subsequently observed trusted values (never lookahead).
class PredictionEvaluator {
public:
    PredictionEvaluator();

    void reset();

    void recordDurationOutcome(float predictedSec, float actualSec, float lowerSec, float upperSec);
    void recordLevelOutcome(float predictedPct, float actualPct, float lowerPct, float upperPct);
    void recordVolumeOutcome(float predictedLiters, float actualLiters, float lowerLiters,
                             float upperLiters);

    PredictionErrorSummary getSummary() const;

    // Persistence helpers
    const ErrorAccumulator& getDurationAcc() const { return durationAcc_; }
    const ErrorAccumulator& getLevelAcc() const { return levelAcc_; }
    const ErrorAccumulator& getVolumeAcc() const { return volumeAcc_; }
    void restore(const ErrorAccumulator& dur, const ErrorAccumulator& lvl,
                 const ErrorAccumulator& vol);

private:
    ErrorAccumulator durationAcc_;
    ErrorAccumulator levelAcc_;
    ErrorAccumulator volumeAcc_;
    float            recentDurationAbsErrEwma_;
};

}  // namespace prediction
}  // namespace tankview

#endif  // TANKVIEW_PREDICTION_EVALUATOR_H
