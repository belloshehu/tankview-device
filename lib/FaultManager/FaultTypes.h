#ifndef TANKVIEW_FAULT_TYPES_H
#define TANKVIEW_FAULT_TYPES_H

#include <stdint.h>

namespace tankview {
namespace fault {

// All 10 required fault categories (Phase 5 Section 6).
enum class FaultCategory : uint8_t {
    SENSOR = 0,
    HYDRAULIC,
    ELECTRICAL,
    PUMP,
    CONFIGURATION,
    STORAGE,
    SYSTEM,
    COMMUNICATION,
    SAFETY,
    PREDICTIVE
};

// Fault severity (strictly separated from FaultConfidence).
enum class FaultSeverity : uint8_t {
    INFO = 0,
    WARNING,
    ERROR,
    CRITICAL
};

// Fault confidence (strictly separated from FaultSeverity).
// Unsupported hardware-dependent faults must NEVER be marked CONFIRMED.
enum class FaultConfidence : uint8_t {
    SUSPECTED = 0,
    PROBABLE,
    CONFIRMED
};

enum class FaultSource : uint8_t {
    SENSOR_MANAGER = 0,
    FLOAT_SENSOR,
    REED_SENSOR,
    PRESSURE_SENSOR,
    PUMP_CONTROLLER,
    FILLING_EVALUATOR,
    SAFETY_MANAGER,
    CONFIG_SERVICE,
    STORAGE,
    SYSTEM_HEALTH,
    HARDWARE_FEEDBACK,
    DRY_RUN_INTERFACE,
    PREDICTION_INTERFACE,
    USER_OPERATOR,
    SIMULATION
};

enum class FaultRecoveryAction : uint8_t {
    NONE = 0,
    AUTO_WHEN_CLEAR,
    USER_ACK_REQUIRED,
    AUTHORIZED_RESET_REQUIRED,
    VERIFY_INSTALLATION,
    CALIBRATE_SENSOR,
    RESTORE_VALID_CONFIG,
    INSPECT_HARDWARE_AND_SERVICE
};

// Bitmask of configurable fault response actions (Phase 5 Section 17).
using FaultResponseMask = uint16_t;

constexpr FaultResponseMask RESP_NONE                   = 0x0000U;
constexpr FaultResponseMask RESP_LOG_ONLY               = 0x0001U;
constexpr FaultResponseMask RESP_DISPLAY_WARNING        = 0x0002U;
constexpr FaultResponseMask RESP_WARNING_INDICATOR      = 0x0004U;
constexpr FaultResponseMask RESP_INHIBIT_START          = 0x0008U;
constexpr FaultResponseMask RESP_STOP_PUMP              = 0x0010U;
constexpr FaultResponseMask RESP_ENTER_LOCKOUT          = 0x0020U;
constexpr FaultResponseMask RESP_REQUIRE_ACK            = 0x0040U;
constexpr FaultResponseMask RESP_REQUIRE_INSTALL_VERIFY = 0x0080U;
constexpr FaultResponseMask RESP_REQUIRE_SERVICE        = 0x0100U;

inline const char* faultCategoryToStr(FaultCategory c) {
    switch (c) {
        case FaultCategory::SENSOR:
            return "SENSOR";
        case FaultCategory::HYDRAULIC:
            return "HYDRAULIC";
        case FaultCategory::ELECTRICAL:
            return "ELECTRICAL";
        case FaultCategory::PUMP:
            return "PUMP";
        case FaultCategory::CONFIGURATION:
            return "CONFIG";
        case FaultCategory::STORAGE:
            return "STORAGE";
        case FaultCategory::SYSTEM:
            return "SYSTEM";
        case FaultCategory::COMMUNICATION:
            return "COMM";
        case FaultCategory::SAFETY:
            return "SAFETY";
        case FaultCategory::PREDICTIVE:
            return "PREDICT";
        default:
            return "UNKNOWN";
    }
}

inline const char* faultSeverityToStr(FaultSeverity s) {
    switch (s) {
        case FaultSeverity::INFO:
            return "INFO";
        case FaultSeverity::WARNING:
            return "WARN";
        case FaultSeverity::ERROR:
            return "ERROR";
        case FaultSeverity::CRITICAL:
            return "CRIT";
        default:
            return "UNK";
    }
}

inline const char* faultConfidenceToStr(FaultConfidence c) {
    switch (c) {
        case FaultConfidence::SUSPECTED:
            return "SUSP";
        case FaultConfidence::PROBABLE:
            return "PROB";
        case FaultConfidence::CONFIRMED:
            return "CONF";
        default:
            return "UNK";
    }
}

inline const char* recoveryActionToStr(FaultRecoveryAction a) {
    switch (a) {
        case FaultRecoveryAction::NONE:
            return "None";
        case FaultRecoveryAction::AUTO_WHEN_CLEAR:
            return "Auto when clear";
        case FaultRecoveryAction::USER_ACK_REQUIRED:
            return "Acknowledge";
        case FaultRecoveryAction::AUTHORIZED_RESET_REQUIRED:
            return "Clear & Reset";
        case FaultRecoveryAction::VERIFY_INSTALLATION:
            return "Verify install";
        case FaultRecoveryAction::CALIBRATE_SENSOR:
            return "Calibrate sens";
        case FaultRecoveryAction::RESTORE_VALID_CONFIG:
            return "Fix/Reset cfg";
        case FaultRecoveryAction::INSPECT_HARDWARE_AND_SERVICE:
            return "Inspect & Svc";
        default:
            return "Inspect";
    }
}

}  // namespace fault
}  // namespace tankview

#endif  // TANKVIEW_FAULT_TYPES_H
