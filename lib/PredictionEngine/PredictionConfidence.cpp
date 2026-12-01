#include "PredictionConfidence.h"

#include <math.h>

#include "app_config.h"

namespace tankview {
namespace prediction {

ConfidenceAssessment PredictionConfidenceEvaluator::evaluate(const ConfidenceInput& in) {
    ConfidenceAssessment out{};
    out.level                    = ConfidenceLevel::CONF_UNAVAILABLE;
    out.readinessIndexPct        = 0.0f;
    out.meetsPredictiveThreshold = false;

    if (in.modelState == ModelState::UNTRAINED || in.modelState == ModelState::INVALIDATED ||
        in.modelState == ModelState::STATE_DISABLED || !in.sensorConfigCompatible ||
        !in.calibrationCompatible || in.validSampleCount == 0U) {
        return out;
    }

    // Factor 1: Sample sufficiency (0..35 pts)
    const float req = static_cast<float>(in.minRequiredSamples > 0U ? in.minRequiredSamples : 5U);
    const float effRatio = fminf(1.0f, in.effectiveSampleCount / (req * 1.5f));
    const float samplePts = 35.0f * effRatio;

    // Factor 2: Historical accuracy / low normalized MAE (0..25 pts)
    const float maePenalty = fminf(1.0f, in.normalizedMaePct / 40.0f);
    const float accuracyPts = 25.0f * (1.0f - maePenalty);

    // Factor 3: Uncertainty width & estimate recency (0..20 pts)
    const float uncPenalty = fminf(1.0f, in.uncertaintyHalfWidthPct / 20.0f);
    const float agePenalty = fminf(1.0f, static_cast<float>(in.estimateAgeSec) /
                                             static_cast<float>(app_config::PRED_MAX_ESTIMATE_AGE_SEC));
    const float freshnessPts = 20.0f * fmaxf(0.0f, 1.0f - (0.65f * uncPenalty + 0.35f * agePenalty));

    // Factor 4: Model freshness (0..10 pts)
    const float modelAgeRatio =
        fminf(1.0f, static_cast<float>(in.modelAgeSec) /
                        static_cast<float>(app_config::PRED_MODEL_STALE_AGE_SEC));
    const float recencyPts = 10.0f * (1.0f - modelAgeRatio);

    // Factor 5: Verification & feedback bonus (0..10 pts)
    float verifyPts = 0.0f;
    if (in.installationVerified) {
        verifyPts += 5.0f;
    }
    if (in.independentFeedbackAvailable) {
        verifyPts += 5.0f;
    }

    float score = samplePts + accuracyPts + freshnessPts + recencyPts + verifyPts;

    if (in.measurementDegraded || in.modelState == ModelState::DEGRADED) {
        score *= 0.60f;
    }
    if (in.modelState == ModelState::STALE) {
        score *= 0.40f;
    }
    if (in.validSampleCount < in.minRequiredSamples) {
        score = fminf(score, 49.0f);
    }

    score = fmaxf(0.0f, fminf(100.0f, score));
    out.readinessIndexPct = score;

    if (score >= 82.0f && in.modelState == ModelState::READY) {
        out.level = ConfidenceLevel::CONF_HIGH;
    } else if (score >= app_config::PRED_MIN_READY_CONFIDENCE_PCT &&
               in.modelState == ModelState::READY) {
        out.level = ConfidenceLevel::CONF_MODERATE;
    } else if (score >= 45.0f) {
        out.level = ConfidenceLevel::CONF_LOW;
    } else {
        out.level = ConfidenceLevel::CONF_VERY_LOW;
    }

    out.meetsPredictiveThreshold =
        (out.level == ConfidenceLevel::CONF_MODERATE || out.level == ConfidenceLevel::CONF_HIGH) &&
        (score >= app_config::PRED_MIN_READY_CONFIDENCE_PCT);
    return out;
}

}  // namespace prediction
}  // namespace tankview
