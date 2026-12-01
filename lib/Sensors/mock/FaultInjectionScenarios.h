#ifndef TANKVIEW_FAULT_INJECTION_SCENARIOS_H
#define TANKVIEW_FAULT_INJECTION_SCENARIOS_H

#include <stdint.h>

namespace tankview {
namespace sensors {
namespace sim {

// All 18 deterministic fault injection scenarios (Phase 5 Section 28).
// Simulated faults are tagged simulatedFault=true and MUST NEVER authorize physical relay activation.
enum class FaultInjectionScenario : uint8_t {
    PRESSURE_DISCONNECTION = 0,
    PRESSURE_COMM_TIMEOUT,
    INVALID_REED_RESISTANCE,
    FLOAT_STUCK_FILLING_REQUEST,
    FLOAT_INSTABILITY,
    SENSOR_DISAGREEMENT,
    ALL_SENSORS_UNAVAILABLE,
    WATER_LEVEL_NOT_INCREASING,
    UNEXPECTED_LEVEL_DECREASE,
    EXCESSIVE_PUMPING_DURATION,
    RAPID_CYCLING,
    INVALID_CONFIGURATION,
    STORAGE_FAILURE,
    UNEXPECTED_RESTART,
    MISSED_CONTROL_LOOP_DEADLINE,
    PUMP_FEEDBACK_MISMATCH,
    EMERGENCY_STOP,
    FAILED_FAULT_RECOVERY
};

inline const char* faultInjectionScenarioName(FaultInjectionScenario s) {
    switch (s) {
        case FaultInjectionScenario::PRESSURE_DISCONNECTION:
            return "PRESSURE_DISCONNECTION";
        case FaultInjectionScenario::PRESSURE_COMM_TIMEOUT:
            return "PRESSURE_COMM_TIMEOUT";
        case FaultInjectionScenario::INVALID_REED_RESISTANCE:
            return "INVALID_REED_RESISTANCE";
        case FaultInjectionScenario::FLOAT_STUCK_FILLING_REQUEST:
            return "FLOAT_STUCK_FILLING_REQUEST";
        case FaultInjectionScenario::FLOAT_INSTABILITY:
            return "FLOAT_INSTABILITY";
        case FaultInjectionScenario::SENSOR_DISAGREEMENT:
            return "SENSOR_DISAGREEMENT";
        case FaultInjectionScenario::ALL_SENSORS_UNAVAILABLE:
            return "ALL_SENSORS_UNAVAILABLE";
        case FaultInjectionScenario::WATER_LEVEL_NOT_INCREASING:
            return "WATER_LEVEL_NOT_INCREASING";
        case FaultInjectionScenario::UNEXPECTED_LEVEL_DECREASE:
            return "UNEXPECTED_LEVEL_DECREASE";
        case FaultInjectionScenario::EXCESSIVE_PUMPING_DURATION:
            return "EXCESSIVE_PUMPING_DURATION";
        case FaultInjectionScenario::RAPID_CYCLING:
            return "RAPID_CYCLING";
        case FaultInjectionScenario::INVALID_CONFIGURATION:
            return "INVALID_CONFIGURATION";
        case FaultInjectionScenario::STORAGE_FAILURE:
            return "STORAGE_FAILURE";
        case FaultInjectionScenario::UNEXPECTED_RESTART:
            return "UNEXPECTED_RESTART";
        case FaultInjectionScenario::MISSED_CONTROL_LOOP_DEADLINE:
            return "MISSED_CONTROL_LOOP_DEADLINE";
        case FaultInjectionScenario::PUMP_FEEDBACK_MISMATCH:
            return "PUMP_FEEDBACK_MISMATCH";
        case FaultInjectionScenario::EMERGENCY_STOP:
            return "EMERGENCY_STOP";
        case FaultInjectionScenario::FAILED_FAULT_RECOVERY:
            return "FAILED_FAULT_RECOVERY";
        default:
            return "UNKNOWN";
    }
}

}  // namespace sim
}  // namespace sensors
}  // namespace tankview

#endif  // TANKVIEW_FAULT_INJECTION_SCENARIOS_H
