#ifndef TANKVIEW_SENSOR_TYPES_H
#define TANKVIEW_SENSOR_TYPES_H

#include <stdint.h>

namespace tankview {
namespace sensors {

enum class SensorType : uint8_t {
    NONE = 0,
    FLOAT_SWITCH,
    RESISTIVE_REED,
    PRESSURE_HX710,
    ULTRASONIC,       // Future — unsupported in Phase 3
    ANALOG_PRESSURE,  // Future — unsupported in Phase 3
    CAPACITIVE,       // Future — unsupported in Phase 3
    MODBUS            // Future — unsupported in Phase 3
};

enum class MeasurementCategory : uint8_t {
    UNKNOWN = 0,
    CONTINUOUS,
    DISCRETE,
    BINARY_THRESHOLD,
    ESTIMATED
};

enum class MeasurementSource : uint8_t {
    UNKNOWN = 0,
    MEASURED,
    ESTIMATED,
    SIMULATED
};

enum class CalibrationStatus : uint8_t {
    UNCONFIGURED = 0,
    UNCALIBRATED,
    INVALID_CALIBRATION,
    CALIBRATED
};

enum class SensorHealthState : uint8_t {
    UNCONFIGURED = 0,
    INITIALIZING,
    CALIBRATION_REQUIRED,
    HEALTHY,
    DEGRADED,
    SUSPECT,
    STALE,
    FAULTY,
    UNAVAILABLE
};

enum class SensorFaultCode : uint8_t {
    NONE = 0,
    NOT_CONFIGURED,
    NOT_INITIALIZED,
    UNSUPPORTED_SENSOR,
    INVALID_CONFIGURATION,
    CALIBRATION_MISSING,
    CALIBRATION_INVALID,
    COMM_FAILURE,
    DATA_READY_TIMEOUT,
    ADC_SATURATED_LOW,
    ADC_SATURATED_HIGH,
    OPEN_CIRCUIT,
    SHORT_CIRCUIT,
    INVALID_RESISTANCE,
    OUT_OF_RANGE,
    UNRECOGNIZED_STEP,
    EXCESSIVE_NOISE,
    IMPLAUSIBLE_RATE,
    EXCESSIVE_SWITCHING,
    UNSTABLE_INPUT,
    SUSPECTED_PNEUMATIC_LEAK,
    SUSPECTED_DRIFT,
    DISCREPANCY_DETECTED,
    STALE_MEASUREMENT
};

enum class FloatSwitchRole : uint8_t {
    PRIMARY_THRESHOLD = 0,
    SECONDARY_THRESHOLD,
    HIGH_LEVEL,
    LOW_LEVEL,
    SOURCE_WATER
};

// Distinguishes the 4 physical float switch installation arrangements (Phase 4 Section 14).
enum class FloatControlMode : uint8_t {
    CABLE_HYSTERESIS = 0,  // Cable float with mechanically separated upper/lower switch points
    FIXED_HIGH_LEVEL,      // Fixed upper stop switch only (never infers low-level start)
    FIXED_LOW_LEVEL,       // Fixed lower demand switch only (never infers full stop)
    SUPPLEMENTARY          // Auxiliary high/low threshold alongside pressure or reed sensor
};

enum class SensorSlot : uint8_t {
    NONE = 0,
    PRIMARY,
    SECONDARY,
    THRESHOLD
};

inline bool isSensorTypeSupportedInPhase3(SensorType type) {
    return type == SensorType::FLOAT_SWITCH || type == SensorType::RESISTIVE_REED ||
           type == SensorType::PRESSURE_HX710;
}

inline bool isUserSelectableSensor(SensorType type) {
    return type == SensorType::NONE || isSensorTypeSupportedInPhase3(type);
}

// User-friendly UI names (Phase 4 Section 5); hides unsupported future types.
inline const char* sensorUserFriendlyName(SensorType type) {
    switch (type) {
        case SensorType::FLOAT_SWITCH:
            return "Float switch";
        case SensorType::RESISTIVE_REED:
            return "Reed switch";
        case SensorType::PRESSURE_HX710:
            return "Pressure sensor";
        case SensorType::NONE:
            return "No sensor";
        default:
            return "Unsupported";
    }
}

inline const char* sensorTypeToStr(SensorType type) {
    switch (type) {
        case SensorType::NONE:
            return "NONE";
        case SensorType::FLOAT_SWITCH:
            return "FLOAT_SWITCH";
        case SensorType::RESISTIVE_REED:
            return "RESISTIVE_REED";
        case SensorType::PRESSURE_HX710:
            return "PRESSURE_HX710B";
        case SensorType::ULTRASONIC:
            return "ULTRASONIC";
        case SensorType::ANALOG_PRESSURE:
            return "ANALOG_PRESSURE";
        case SensorType::CAPACITIVE:
            return "CAPACITIVE";
        case SensorType::MODBUS:
            return "MODBUS";
        default:
            return "UNKNOWN";
    }
}

inline const char* sensorHealthToStr(SensorHealthState state) {
    switch (state) {
        case SensorHealthState::UNCONFIGURED:
            return "UNCONFIGURED";
        case SensorHealthState::INITIALIZING:
            return "INITIALIZING";
        case SensorHealthState::CALIBRATION_REQUIRED:
            return "CAL_REQUIRED";
        case SensorHealthState::HEALTHY:
            return "HEALTHY";
        case SensorHealthState::DEGRADED:
            return "DEGRADED";
        case SensorHealthState::SUSPECT:
            return "SUSPECT";
        case SensorHealthState::STALE:
            return "STALE";
        case SensorHealthState::FAULTY:
            return "FAULTY";
        case SensorHealthState::UNAVAILABLE:
            return "UNAVAILABLE";
        default:
            return "UNKNOWN";
    }
}

inline const char* measurementSourceToStr(MeasurementSource src) {
    switch (src) {
        case MeasurementSource::MEASURED:
            return "MEASURED";
        case MeasurementSource::ESTIMATED:
            return "ESTIMATED";
        case MeasurementSource::SIMULATED:
            return "SIMULATED";
        case MeasurementSource::UNKNOWN:
        default:
            return "UNKNOWN";
    }
}

inline const char* sensorFaultToStr(SensorFaultCode fault) {
    switch (fault) {
        case SensorFaultCode::NONE:
            return "NONE";
        case SensorFaultCode::NOT_CONFIGURED:
            return "NOT_CONFIGURED";
        case SensorFaultCode::NOT_INITIALIZED:
            return "NOT_INITIALIZED";
        case SensorFaultCode::UNSUPPORTED_SENSOR:
            return "UNSUPPORTED";
        case SensorFaultCode::INVALID_CONFIGURATION:
            return "INVALID_CONFIG";
        case SensorFaultCode::CALIBRATION_MISSING:
            return "CAL_MISSING";
        case SensorFaultCode::CALIBRATION_INVALID:
            return "CAL_INVALID";
        case SensorFaultCode::COMM_FAILURE:
            return "COMM_FAIL";
        case SensorFaultCode::DATA_READY_TIMEOUT:
            return "DRDY_TIMEOUT";
        case SensorFaultCode::ADC_SATURATED_LOW:
            return "ADC_SAT_LOW";
        case SensorFaultCode::ADC_SATURATED_HIGH:
            return "ADC_SAT_HIGH";
        case SensorFaultCode::OPEN_CIRCUIT:
            return "OPEN_CIRCUIT";
        case SensorFaultCode::SHORT_CIRCUIT:
            return "SHORT_CIRCUIT";
        case SensorFaultCode::INVALID_RESISTANCE:
            return "INVALID_RES";
        case SensorFaultCode::OUT_OF_RANGE:
            return "OUT_OF_RANGE";
        case SensorFaultCode::UNRECOGNIZED_STEP:
            return "UNKNOWN_STEP";
        case SensorFaultCode::EXCESSIVE_NOISE:
            return "HIGH_NOISE";
        case SensorFaultCode::IMPLAUSIBLE_RATE:
            return "BAD_RATE";
        case SensorFaultCode::EXCESSIVE_SWITCHING:
            return "CHATTERING";
        case SensorFaultCode::UNSTABLE_INPUT:
            return "UNSTABLE";
        case SensorFaultCode::SUSPECTED_PNEUMATIC_LEAK:
            return "SUSPECT_LEAK";
        case SensorFaultCode::SUSPECTED_DRIFT:
            return "SUSPECT_DRIFT";
        case SensorFaultCode::DISCREPANCY_DETECTED:
            return "DISCREPANCY";
        case SensorFaultCode::STALE_MEASUREMENT:
            return "STALE";
        default:
            return "FAULT";
    }
}

}  // namespace sensors
}  // namespace tankview

#endif  // TANKVIEW_SENSOR_TYPES_H
