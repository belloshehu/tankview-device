#ifndef TANKVIEW_SAFETY_STATE_H
#define TANKVIEW_SAFETY_STATE_H

#include <stdint.h>

namespace tankview {
namespace safety {

// All 7 safety operating states (Phase 5 Section 7).
// Note: NORMAL does NOT automatically authorize physical pump operation.
enum class SafetyState : uint8_t {
    INITIALIZING = 0,
    NORMAL,
    DEGRADED,
    RESTRICTED,
    SHUTDOWN_REQUIRED,
    LOCKOUT,
    RECOVERY_PENDING
};

inline const char* safetyStateToStr(SafetyState s) {
    switch (s) {
        case SafetyState::INITIALIZING:
            return "INIT";
        case SafetyState::NORMAL:
            return "NORMAL";
        case SafetyState::DEGRADED:
            return "DEGRADED";
        case SafetyState::RESTRICTED:
            return "RESTRICT";
        case SafetyState::SHUTDOWN_REQUIRED:
            return "SHUTDOWN";
        case SafetyState::LOCKOUT:
            return "LOCKOUT";
        case SafetyState::RECOVERY_PENDING:
            return "RECOVERY";
        default:
            return "UNKNOWN";
    }
}

}  // namespace safety
}  // namespace tankview

#endif  // TANKVIEW_SAFETY_STATE_H
