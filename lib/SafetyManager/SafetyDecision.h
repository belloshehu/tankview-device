#ifndef TANKVIEW_SAFETY_DECISION_H
#define TANKVIEW_SAFETY_DECISION_H

#include <stddef.h>
#include <stdint.h>

#include "FaultTypes.h"
#include "HalTypes.h"
#include "SafetyAuthorizer.h"
#include "SafetyState.h"

namespace tankview {
namespace safety {

constexpr size_t kMaxDecisionFaultIds = 8U;

// Structured SafetyDecision exposed by SafetyManager (Phase 5 Section 4).
struct SafetyDecision {
    SafetyState                 safetyState;
    bool                        startPermitted;
    bool                        continueRunningPermitted;
    bool                        shutdownRequired;
    bool                        lockoutRequired;
    uint32_t                    maxPermittedRuntimeSec;
    size_t                      activeFaultCount;
    uint32_t                    activeFaultIds[kMaxDecisionFaultIds];
    SafetyRejectionReason       rejectionReason;
    fault::FaultRecoveryAction  requiredRecoveryAction;
    hal::TimeMs                 decisionTimestampMs;
};

}  // namespace safety
}  // namespace tankview

#endif  // TANKVIEW_SAFETY_DECISION_H
