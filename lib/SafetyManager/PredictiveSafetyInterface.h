#ifndef TANKVIEW_PREDICTIVE_SAFETY_INTERFACE_H
#define TANKVIEW_PREDICTIVE_SAFETY_INTERFACE_H

#include <stdint.h>

#include "HalTypes.h"

namespace tankview {
namespace safety {

// Structured proposal contract for Phase 7 PredictionEngine -> SafetyManager vetting.
// Physical predictive pumping remains strictly DISABLED in production (DEC-SEC-04).
struct PredictivePumpingProposal {
    float       estimatedWaterLevelPct;
    float       lowerLevelBoundPct;
    float       upperLevelBoundPct;
    float       predictionConfidencePct;   // 0..100 heuristic readiness index (not probability)
    hal::TimeMs predictionAgeMs;
    uint32_t    proposedDurationSec;
    uint32_t    maxPermittedDurationSec;
    uint16_t    supportingHistoryCycles;
    bool        directSensorAvailable;
    uint32_t    modelRevision;

    // Phase 7 extensions (default-initialized for backwards compatibility with Phase 5 tests)
    uint32_t    configRevision;
    hal::TimeMs createdAtMs;
    hal::TimeMs expiresAtMs;
    bool        modelReady;
    bool        highLevelSafetyActive;
    bool        independentOverflowAvailable;
    bool        dryRunProtectionAvailable;
    bool        isPhysicalRelay;
};

enum class PredictiveRejectionReason : uint8_t {
    NONE = 0,
    PREDICTIVE_MODE_DISABLED,
    ACTIVE_CRITICAL_FAULT,
    LOCKOUT_ACTIVE,
    INSTALLATION_UNVERIFIED,
    CONFIG_INVALID,
    INSUFFICIENT_HISTORY,
    LOW_CONFIDENCE,
    EXCESSIVE_UNCERTAINTY,
    STALE_PREDICTION,
    RUNTIME_EXCEEDS_CAP,
    INDEPENDENT_PROTECTION_UNAVAILABLE,
    // Phase 7 additions
    CONFIG_REVISION_MISMATCH,
    RECOMMENDATION_EXPIRED,
    HIGH_LEVEL_SAFETY_ACTIVE,
    MODEL_NOT_READY,
    RESTART_RESTRICTION_ACTIVE,
    PHYSICAL_PREDICTIVE_PROHIBITED
};

inline const char* predictiveRejectionToStr(PredictiveRejectionReason r) {
    switch (r) {
        case PredictiveRejectionReason::NONE:
            return "OK";
        case PredictiveRejectionReason::PREDICTIVE_MODE_DISABLED:
            return "PRED_DISABLED";
        case PredictiveRejectionReason::ACTIVE_CRITICAL_FAULT:
            return "CRIT_FAULT";
        case PredictiveRejectionReason::LOCKOUT_ACTIVE:
            return "LOCKOUT";
        case PredictiveRejectionReason::INSTALLATION_UNVERIFIED:
            return "INST_UNVER";
        case PredictiveRejectionReason::CONFIG_INVALID:
            return "CFG_INVALID";
        case PredictiveRejectionReason::INSUFFICIENT_HISTORY:
            return "LOW_HISTORY";
        case PredictiveRejectionReason::LOW_CONFIDENCE:
            return "LOW_CONF";
        case PredictiveRejectionReason::EXCESSIVE_UNCERTAINTY:
            return "HIGH_UNCERT";
        case PredictiveRejectionReason::STALE_PREDICTION:
            return "STALE_PRED";
        case PredictiveRejectionReason::RUNTIME_EXCEEDS_CAP:
            return "DUR_CAP";
        case PredictiveRejectionReason::INDEPENDENT_PROTECTION_UNAVAILABLE:
            return "NO_INDEP_PROT";
        case PredictiveRejectionReason::CONFIG_REVISION_MISMATCH:
            return "CFG_REV_MISM";
        case PredictiveRejectionReason::RECOMMENDATION_EXPIRED:
            return "REC_EXPIRED";
        case PredictiveRejectionReason::HIGH_LEVEL_SAFETY_ACTIVE:
            return "HIGH_LVL_ACT";
        case PredictiveRejectionReason::MODEL_NOT_READY:
            return "MDL_NOT_RDY";
        case PredictiveRejectionReason::RESTART_RESTRICTION_ACTIVE:
            return "RESTART_HOLD";
        case PredictiveRejectionReason::PHYSICAL_PREDICTIVE_PROHIBITED:
            return "PHYS_PRED_OFF";
        default:
            return "REJECTED";
    }
}

struct PredictiveAuthorizationResult {
    bool                      permitted;
    uint32_t                  approvedMaxDurationSec;
    PredictiveRejectionReason reason;
};

}  // namespace safety
}  // namespace tankview

#endif  // TANKVIEW_PREDICTIVE_SAFETY_INTERFACE_H
