#ifndef TANKVIEW_FAULT_CODE_H
#define TANKVIEW_FAULT_CODE_H

#include <stdint.h>

#include "FaultTypes.h"

namespace tankview {
namespace fault {

enum class FaultCode : uint16_t {
    NONE = 0,

    // General Sensor Faults (100-119)
    SENSOR_UNAVAILABLE = 100,
    SENSOR_COMM_FAILURE = 101,
    SENSOR_CALIBRATION_INVALID = 102,
    SENSOR_STALE = 103,
    SENSOR_ADC_SATURATION = 104,
    SENSOR_NOISE_EXCESSIVE = 105,
    SENSOR_DISAGREEMENT = 106,
    SENSOR_UNEXPECTED_TRANSITION = 107,
    SENSOR_INIT_FAILED = 108,
    SENSOR_CONFIG_FAILED = 109,
    ALL_SENSORS_UNAVAILABLE = 110,

    // Float Switch Faults (120-129)
    FLOAT_INSTABILITY = 120,
    FLOAT_EXCESSIVE_SWITCHING = 121,
    FLOAT_RUNTIME_EXCEEDED = 122,

    // Resistive Reed Faults (130-139)
    REED_INVALID_RESISTANCE = 130,
    REED_STEP_OSCILLATION = 131,
    REED_UNRECOGNIZED_RANGE = 132,

    // Pressure HX710B Faults (140-149)
    PRESSURE_OUT_OF_RANGE = 140,
    PRESSURE_IMPLAUSIBLE_CHANGE = 141,
    PRESSURE_PNEUMATIC_LEAK_SUSPECTED = 142,
    PRESSURE_DRIFT_SUSPECTED = 143,

    // Hydraulic / Filling / Overflow / Dry-Run (200-229)
    FILLING_PROGRESS_INSUFFICIENT = 200,
    WATER_LEVEL_NOT_INCREASING = 201,
    UNEXPECTED_LEVEL_DECREASE = 202,
    FILLING_DURATION_EXCEEDED = 203,
    OVERFLOW_RISK_HIGH_LEVEL = 210,
    DRY_RUN_PROTECTION_UNAVAILABLE = 220,
    DRY_RUN_ALARM = 221,

    // Pump / Runtime / Feedback / Electrical (300-329)
    MAX_RUNTIME_EXCEEDED = 300,
    RAPID_CYCLING_LIMIT = 301,
    PUMP_FEEDBACK_NOT_OPERATING = 310,
    PUMP_FEEDBACK_STILL_OPERATING = 311,
    RELAY_CONTACT_FAILURE = 312,
    ELECTRICAL_OVERLOAD = 320,
    ELECTRICAL_UNDERLOAD = 321,
    SUPPLY_VOLTAGE_ABNORMAL = 322,

    // Configuration & Storage (400-419)
    CONFIG_INVALID = 400,
    CONFIG_CORRUPTED = 401,
    STORAGE_FAILURE = 410,
    INSTALLATION_UNVERIFIED = 415,

    // System, Watchdog, Reset & Comms (500-529)
    UNEXPECTED_RESET = 500,
    WATCHDOG_RESET = 501,
    LOOP_DEADLINE_EXCEEDED = 502,
    LOW_HEAP_WARNING = 503,
    LOW_HEAP_CRITICAL = 504,
    EVENT_QUEUE_OVERFLOW = 505,
    DISPLAY_COMM_ERROR = 510,

    // Safety & Predictive Boundaries (600-629)
    EMERGENCY_STOP_ACTIVE = 600,
    SAFETY_PRODUCTION_PROHIBITED = 601,
    PREDICTIVE_MODE_DISABLED = 610,
    PREDICTIVE_PROPOSAL_REJECTED = 611
};

struct FaultCodeMetadata {
    FaultCode           code;
    FaultCategory       category;
    FaultSeverity       defaultSeverity;
    FaultResponseMask   defaultResponse;
    bool                mandatoryNonDisableable;
    FaultRecoveryAction defaultRecovery;
    const char*         shortName;
    const char*         description;
    const char*         correctiveAction;
};

const FaultCodeMetadata& getFaultMetadata(FaultCode code);

}  // namespace fault
}  // namespace tankview

#endif  // TANKVIEW_FAULT_CODE_H
