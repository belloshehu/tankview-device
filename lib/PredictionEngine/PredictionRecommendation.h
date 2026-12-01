#ifndef TANKVIEW_PREDICTION_RECOMMENDATION_H
#define TANKVIEW_PREDICTION_RECOMMENDATION_H

#include <stdint.h>

#include "HalTypes.h"
#include "PredictionConfidence.h"
#include "PredictiveSafetyInterface.h"

namespace tankview {
namespace prediction {

enum class RecommendationType : uint8_t {
    CONTINUE_MONITORING = 0,
    REFILL_LIKELY_SOON,
    FILLING_DURATION_ESTIMATE,
    SENSOR_CHECK_RECOMMENDED,
    ABNORMAL_FILLING_SUSPECTED,
    PREDICTIVE_START_CANDIDATE,
    PREDICTIVE_STOP_CANDIDATE
};

inline const char* recommendationTypeToStr(RecommendationType t) {
    switch (t) {
        case RecommendationType::CONTINUE_MONITORING:
            return "MONITOR";
        case RecommendationType::REFILL_LIKELY_SOON:
            return "REFILL_SOON";
        case RecommendationType::FILLING_DURATION_ESTIMATE:
            return "FILL_DUR";
        case RecommendationType::SENSOR_CHECK_RECOMMENDED:
            return "CHK_SENSOR";
        case RecommendationType::ABNORMAL_FILLING_SUSPECTED:
            return "ABNORM_FILL";
        case RecommendationType::PREDICTIVE_START_CANDIDATE:
            return "PRED_START";
        case RecommendationType::PREDICTIVE_STOP_CANDIDATE:
            return "PRED_STOP";
        default:
            return "UNKNOWN";
    }
}

// Structured advisory recommendation emitted by PredictionEngine (Phase 7 Section 24).
// PredictionEngine NEVER directly activates or deactivates the pump relay; SafetyManager
// and PumpController retain final authority.
struct PredictiveRecommendationRecord {
    uint32_t                          recommendationId;
    RecommendationType                type;
    hal::TimeMs                       createdAtMs;
    hal::TimeMs                       expiresAtMs;
    uint32_t                          modelRevision;
    uint32_t                          configRevision;

    bool                              hasEstimatedLevel;
    float                             estimatedLevelPct;
    float                             lowerLevelBoundPct;
    float                             upperLevelBoundPct;

    uint32_t                          expectedTargetDurationSec;
    uint32_t                          proposedDurationSec;
    uint32_t                          maxPermittedDurationSec;

    ConfidenceLevel                   confidenceLevel;
    float                             confidenceScorePct;
    uint16_t                          supportingSamples;

    bool                              safetyEvaluated;
    bool                              safetyPermitted;
    safety::PredictiveRejectionReason safetyRejection;
    bool                              requiresIndependentOverflow;
    bool                              requiresDryRunProtection;
    char                              supportingEvidence[36];

    bool isExpired(hal::TimeMs nowMs) const {
        return (expiresAtMs != 0UL) && (static_cast<int32_t>(nowMs - expiresAtMs) > 0);
    }
};

}  // namespace prediction
}  // namespace tankview

#endif  // TANKVIEW_PREDICTION_RECOMMENDATION_H
