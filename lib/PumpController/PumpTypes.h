#ifndef TANKVIEW_PUMP_TYPES_H
#define TANKVIEW_PUMP_TYPES_H

#include <stdint.h>

namespace tankview {
namespace pump {

// Operating mode is strictly separated from PumpState.
enum class PumpMode : uint8_t {
    OFF = 0,
    AUTOMATIC,
    MANUAL,
    PREDICTIVE,  // Defined in Phase 4; returns NOT_READY until Phase 7 + safety verified
    SERVICE      // Restricted diagnostics; physical relay stays disabled pending verification
};

// Deterministic pump state machine states (avoid bare DISABLED due to Arduino GPIO macro).
enum class PumpState : uint8_t {
    INITIALIZING = 0,
    STATE_DISABLED,
    IDLE,
    START_PENDING,
    RUNNING,
    STOPPING,
    COOLDOWN,
    CONFIGURATION_PENDING,
    FAULT_LOCKOUT
};

enum class ThresholdBasis : uint8_t {
    WATER_LEVEL_PERCENT = 0,
    WATER_VOLUME_PERCENT,
    FLOAT_SWITCH_STATE
};

enum class PowerRestorePolicy : uint8_t {
    STAY_OFF_SAFE = 0,          // Always boot inactive; require explicit mode/start
    RESUME_AUTOMATIC_DELAYED    // Restore mode preference after cooldown (never immediate relay ON)
};

enum class FaultResetPolicy : uint8_t {
    EXPLICIT_AUTHORIZED_ONLY = 0,
    AUTO_CLEAR_NON_CRITICAL
};

// All 18 structured pump stop reasons (Phase 4 Section 22).
enum class PumpStopReason : uint8_t {
    NONE = 0,
    TARGET_LEVEL_REACHED,
    FLOAT_SWITCH_STOP,
    MANUAL_STOP,
    MODE_CHANGED,
    SENSOR_CONFIGURATION_CHANGED,
    EMERGENCY_STOP,
    MAXIMUM_RUNTIME_REACHED,
    SENSOR_FAILURE,
    SENSOR_STALE,
    SENSOR_DISAGREEMENT,
    SAFETY_INTERLOCK,
    SOURCE_WATER_UNAVAILABLE,
    DRY_RUN_DETECTED,
    ELECTRICAL_FAULT,
    POWER_INTERRUPTION,
    SYSTEM_RESET,
    CONFIGURATION_INVALID,
    UNKNOWN
};

enum class PumpTransitionReason : uint8_t {
    BOOT_INIT = 0,
    INIT_COMPLETE,
    MODE_SET_OFF,
    MODE_ENABLED,
    AUTO_DEMAND_DETECTED,
    MANUAL_START_REQUESTED,
    START_CONFIRMED,
    START_ABORTED,
    STOP_CONDITION_MET,
    RELAY_DEENERGIZED,
    COOLDOWN_COMPLETE,
    CONFIG_CHANGE_BEGIN,
    CONFIG_CHANGE_END,
    CRITICAL_FAULT_TRIP,
    EMERGENCY_SHUTDOWN,
    FAULT_RESET_CLEARED
};

inline const char* pumpModeToStr(PumpMode mode) {
    switch (mode) {
        case PumpMode::OFF:
            return "OFF";
        case PumpMode::AUTOMATIC:
            return "AUTO";
        case PumpMode::MANUAL:
            return "MANUAL";
        case PumpMode::PREDICTIVE:
            return "PREDICT";
        case PumpMode::SERVICE:
            return "SERVICE";
        default:
            return "UNKNOWN";
    }
}

inline const char* pumpStateToStr(PumpState state) {
    switch (state) {
        case PumpState::INITIALIZING:
            return "INIT";
        case PumpState::STATE_DISABLED:
            return "DISABLED";
        case PumpState::IDLE:
            return "IDLE";
        case PumpState::START_PENDING:
            return "STARTING";
        case PumpState::RUNNING:
            return "RUNNING";
        case PumpState::STOPPING:
            return "STOPPING";
        case PumpState::COOLDOWN:
            return "COOLDOWN";
        case PumpState::CONFIGURATION_PENDING:
            return "CFG_PEND";
        case PumpState::FAULT_LOCKOUT:
            return "LOCKOUT";
        default:
            return "UNKNOWN";
    }
}

inline const char* pumpStopReasonToStr(PumpStopReason reason) {
    switch (reason) {
        case PumpStopReason::NONE:
            return "NONE";
        case PumpStopReason::TARGET_LEVEL_REACHED:
            return "TARGET_REACHED";
        case PumpStopReason::FLOAT_SWITCH_STOP:
            return "FLOAT_STOP";
        case PumpStopReason::MANUAL_STOP:
            return "MANUAL_STOP";
        case PumpStopReason::MODE_CHANGED:
            return "MODE_CHANGED";
        case PumpStopReason::SENSOR_CONFIGURATION_CHANGED:
            return "SENSOR_CFG_CHG";
        case PumpStopReason::EMERGENCY_STOP:
            return "EMERGENCY_STOP";
        case PumpStopReason::MAXIMUM_RUNTIME_REACHED:
            return "MAX_RUNTIME";
        case PumpStopReason::SENSOR_FAILURE:
            return "SENSOR_FAIL";
        case PumpStopReason::SENSOR_STALE:
            return "SENSOR_STALE";
        case PumpStopReason::SENSOR_DISAGREEMENT:
            return "SENSOR_DISAGREE";
        case PumpStopReason::SAFETY_INTERLOCK:
            return "SAFETY_INTERLOCK";
        case PumpStopReason::SOURCE_WATER_UNAVAILABLE:
            return "NO_SOURCE";
        case PumpStopReason::DRY_RUN_DETECTED:
            return "DRY_RUN";
        case PumpStopReason::ELECTRICAL_FAULT:
            return "ELEC_FAULT";
        case PumpStopReason::POWER_INTERRUPTION:
            return "POWER_LOSS";
        case PumpStopReason::SYSTEM_RESET:
            return "SYS_RESET";
        case PumpStopReason::CONFIGURATION_INVALID:
            return "CFG_INVALID";
        case PumpStopReason::UNKNOWN:
        default:
            return "UNKNOWN";
    }
}

}  // namespace pump
}  // namespace tankview

#endif  // TANKVIEW_PUMP_TYPES_H
