#ifndef TANKVIEW_PREDICTION_CONFIDENCE_H
#define TANKVIEW_PREDICTION_CONFIDENCE_H

#include <stdint.h>

#include "ModelTypes.h"

namespace tankview {
namespace prediction {

// Prefixed enumerators avoid Arduino esp32-hal-gpio.h LOW/HIGH macro collisions.
enum class ConfidenceLevel : uint8_t {
    CONF_UNAVAILABLE = 0,
    CONF_VERY_LOW,
    CONF_LOW,
    CONF_MODERATE,
    CONF_HIGH
};

inline const char* confidenceLevelToStr(ConfidenceLevel c) {
    switch (c) {
        case ConfidenceLevel::CONF_UNAVAILABLE:
            return "UNAVAIL";
        case ConfidenceLevel::CONF_VERY_LOW:
            return "VERY_LOW";
        case ConfidenceLevel::CONF_LOW:
            return "LOW";
        case ConfidenceLevel::CONF_MODERATE:
            return "MODERATE";
        case ConfidenceLevel::CONF_HIGH:
            return "HIGH";
        default:
            return "UNAVAIL";
    }
}

struct ConfidenceInput {
    ModelState modelState;
    uint32_t   validSampleCount;
    float      effectiveSampleCount;
    uint16_t   minRequiredSamples;
    uint32_t   modelAgeSec;
    uint32_t   estimateAgeSec;
    float      uncertaintyHalfWidthPct;
    float      normalizedMaePct;
    bool       sensorConfigCompatible;
    bool       calibrationCompatible;
    bool       installationVerified;
    bool       independentFeedbackAvailable;
    bool       measurementDegraded;
};

struct ConfidenceAssessment {
    ConfidenceLevel level;
    // Heuristic 0..100 readiness index for comparative ranking & thresholds.
    // Explicitly NOT a calibrated statistical probability of correctness (Section 21).
    float           readinessIndexPct;
    bool            meetsPredictiveThreshold;
};

class PredictionConfidenceEvaluator {
public:
    static ConfidenceAssessment evaluate(const ConfidenceInput& in);
};

}  // namespace prediction
}  // namespace tankview

#endif  // TANKVIEW_PREDICTION_CONFIDENCE_H
