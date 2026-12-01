#include "PredictionEvaluator.h"

#include <math.h>

namespace tankview {
namespace prediction {

void ErrorAccumulator::reset() {
    evaluatedCount      = 0U;
    withinIntervalCount = 0U;
    sumAbsError         = 0.0;
    sumSquaredError     = 0.0;
    sumSignedError      = 0.0;
    sumAbsActual        = 0.0;
}

void ErrorAccumulator::record(float predicted, float actual, float lowerBound, float upperBound) {
    if (!isfinite(predicted) || !isfinite(actual)) {
        return;
    }
    const double err = static_cast<double>(predicted - actual);
    ++evaluatedCount;
    sumAbsError += fabs(err);
    sumSquaredError += err * err;
    sumSignedError += err;
    sumAbsActual += fabs(static_cast<double>(actual));
    if (actual >= lowerBound && actual <= upperBound) {
        ++withinIntervalCount;
    }
}

float ErrorAccumulator::mae() const {
    return (evaluatedCount > 0U)
               ? static_cast<float>(sumAbsError / static_cast<double>(evaluatedCount))
               : 0.0f;
}

float ErrorAccumulator::rmse() const {
    return (evaluatedCount > 0U)
               ? static_cast<float>(sqrt(sumSquaredError / static_cast<double>(evaluatedCount)))
               : 0.0f;
}

float ErrorAccumulator::meanSignedError() const {
    return (evaluatedCount > 0U)
               ? static_cast<float>(sumSignedError / static_cast<double>(evaluatedCount))
               : 0.0f;
}

float ErrorAccumulator::normalizedMaePct() const {
    if (evaluatedCount == 0U || sumAbsActual < 1e-3) {
        return 0.0f;
    }
    return static_cast<float>((sumAbsError / sumAbsActual) * 100.0);
}

float ErrorAccumulator::intervalCoveragePct() const {
    if (evaluatedCount == 0U) {
        return 0.0f;
    }
    return (static_cast<float>(withinIntervalCount) / static_cast<float>(evaluatedCount)) * 100.0f;
}

PredictionEvaluator::PredictionEvaluator() : recentDurationAbsErrEwma_(0.0f) {
    reset();
}

void PredictionEvaluator::reset() {
    durationAcc_.reset();
    levelAcc_.reset();
    volumeAcc_.reset();
    recentDurationAbsErrEwma_ = 0.0f;
}

void PredictionEvaluator::recordDurationOutcome(float predictedSec, float actualSec, float lowerSec,
                                                float upperSec) {
    durationAcc_.record(predictedSec, actualSec, lowerSec, upperSec);
    const float absErr = fabsf(predictedSec - actualSec);
    if (durationAcc_.evaluatedCount == 1U) {
        recentDurationAbsErrEwma_ = absErr;
    } else {
        recentDurationAbsErrEwma_ = (0.30f * absErr) + (0.70f * recentDurationAbsErrEwma_);
    }
}

void PredictionEvaluator::recordLevelOutcome(float predictedPct, float actualPct, float lowerPct,
                                             float upperPct) {
    levelAcc_.record(predictedPct, actualPct, lowerPct, upperPct);
}

void PredictionEvaluator::recordVolumeOutcome(float predictedLiters, float actualLiters,
                                              float lowerLiters, float upperLiters) {
    volumeAcc_.record(predictedLiters, actualLiters, lowerLiters, upperLiters);
}

PredictionErrorSummary PredictionEvaluator::getSummary() const {
    PredictionErrorSummary s{};
    s.durationEvaluatedCount      = durationAcc_.evaluatedCount;
    s.durationMaeSec              = durationAcc_.mae();
    s.durationRmseSec             = durationAcc_.rmse();
    s.durationMeanSignedErrSec    = durationAcc_.meanSignedError();
    s.durationNormalizedMaePct    = durationAcc_.normalizedMaePct();
    s.durationIntervalCoveragePct = durationAcc_.intervalCoveragePct();

    s.levelEvaluatedCount         = levelAcc_.evaluatedCount;
    s.levelMaePct                 = levelAcc_.mae();
    s.levelRmsePct                = levelAcc_.rmse();
    s.levelMeanSignedErrPct       = levelAcc_.meanSignedError();
    s.levelIntervalCoveragePct    = levelAcc_.intervalCoveragePct();

    s.volumeEvaluatedCount        = volumeAcc_.evaluatedCount;
    s.volumeMaeLiters             = volumeAcc_.mae();
    s.volumeRmseLiters            = volumeAcc_.rmse();

    s.errorIncreasingTrend = (durationAcc_.evaluatedCount >= 6U) &&
                             (recentDurationAbsErrEwma_ > (1.5f * s.durationMaeSec + 5.0f));
    return s;
}

void PredictionEvaluator::restore(const ErrorAccumulator& dur, const ErrorAccumulator& lvl,
                                  const ErrorAccumulator& vol) {
    durationAcc_              = dur;
    levelAcc_                 = lvl;
    volumeAcc_                = vol;
    recentDurationAbsErrEwma_ = dur.mae();
}

}  // namespace prediction
}  // namespace tankview
