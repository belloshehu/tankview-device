#ifndef TANKVIEW_COMMAND_TYPES_H
#define TANKVIEW_COMMAND_TYPES_H

#include <stddef.h>
#include <stdint.h>

#include "AuthTypes.h"
#include "HalTypes.h"
#include "PumpTypes.h"
#include "SensorTypes.h"

namespace tankview {
namespace commands {

enum class GatewayCommandType : uint8_t {
    GCMD_NONE = 0,
    GCMD_PUMP_EMERGENCY_STOP,
    GCMD_PUMP_STOP,
    GCMD_PUMP_START_MANUAL,
    GCMD_PUMP_SET_MODE,
    GCMD_SENSOR_SET_SELECTION,
    GCMD_CONFIG_PATCH,
    GCMD_FAULT_ACKNOWLEDGE,
    GCMD_FAULT_RESET,
    GCMD_PREDICTION_RESET,
    GCMD_NETWORK_SCAN,
    GCMD_NETWORK_RECONNECT,
    GCMD_NETWORK_SET_MODE
};

enum class GatewayCommandSource : uint8_t {
    GSRC_REST_API = 0,
    GSRC_WEB_DASHBOARD,
    GSRC_PHYSICAL_BUTTON,
    GSRC_BLE,
    GSRC_MOBILE_APP,
    GSRC_CLOUD,
    GSRC_SYSTEM
};

enum class GatewayCommandState : uint8_t {
    GSTATE_RECEIVED = 0,
    GSTATE_ACCEPTED,
    GSTATE_QUEUED,
    GSTATE_EXECUTING,
    GSTATE_COMPLETED,
    GSTATE_REJECTED,
    GSTATE_EXPIRED,
    GSTATE_FAILED
};

inline const char* gatewayCommandStateToStr(GatewayCommandState s) {
    switch (s) {
        case GatewayCommandState::GSTATE_RECEIVED:
            return "RECEIVED";
        case GatewayCommandState::GSTATE_ACCEPTED:
            return "ACCEPTED";
        case GatewayCommandState::GSTATE_QUEUED:
            return "QUEUED";
        case GatewayCommandState::GSTATE_EXECUTING:
            return "EXECUTING";
        case GatewayCommandState::GSTATE_COMPLETED:
            return "COMPLETED";
        case GatewayCommandState::GSTATE_REJECTED:
            return "REJECTED";
        case GatewayCommandState::GSTATE_EXPIRED:
            return "EXPIRED";
        case GatewayCommandState::GSTATE_FAILED:
        default:
            return "FAILED";
    }
}

inline const char* gatewayCommandTypeToStr(GatewayCommandType t) {
    switch (t) {
        case GatewayCommandType::GCMD_PUMP_EMERGENCY_STOP:
            return "PUMP_EMERGENCY_STOP";
        case GatewayCommandType::GCMD_PUMP_STOP:
            return "PUMP_STOP";
        case GatewayCommandType::GCMD_PUMP_START_MANUAL:
            return "PUMP_START_MANUAL";
        case GatewayCommandType::GCMD_PUMP_SET_MODE:
            return "PUMP_SET_MODE";
        case GatewayCommandType::GCMD_SENSOR_SET_SELECTION:
            return "SENSOR_SET_SELECTION";
        case GatewayCommandType::GCMD_CONFIG_PATCH:
            return "CONFIG_PATCH";
        case GatewayCommandType::GCMD_FAULT_ACKNOWLEDGE:
            return "FAULT_ACKNOWLEDGE";
        case GatewayCommandType::GCMD_FAULT_RESET:
            return "FAULT_RESET";
        case GatewayCommandType::GCMD_PREDICTION_RESET:
            return "PREDICTION_RESET";
        case GatewayCommandType::GCMD_NETWORK_SCAN:
            return "NETWORK_SCAN";
        case GatewayCommandType::GCMD_NETWORK_RECONNECT:
            return "NETWORK_RECONNECT";
        case GatewayCommandType::GCMD_NETWORK_SET_MODE:
            return "NETWORK_SET_MODE";
        default:
            return "NONE";
    }
}

struct GatewayCommand {
    uint32_t              numericId;
    char                  commandId[20];
    char                  clientDedupKey[24];
    GatewayCommandType    type;
    GatewayCommandSource  source;
    uint8_t               priority;  // Lower number = higher priority (0 = E-stop, 1 = stop, 2 = normal)
    hal::TimeMs           createdAtMs;
    hal::TimeMs           expiresAtMs;
    uint32_t              expectedConfigRevision;  // 0 = wildcard
    uint8_t               requiredPermission;      // Phase 10 auth::Permission enum value
    security::AuthContext auth;

    // Typed fixed-size command parameters (zero heap!)
    uint32_t              durationSec;
    pump::PumpMode        targetMode;
    sensors::SensorType   primarySensor;
    sensors::SensorType   secondarySensor;
    bool                  hasPrimarySensor;
    bool                  hasSecondarySensor;
    uint32_t              faultId;      // 0 = acknowledge all
    bool                  confirmed;
    uint32_t              maxRuntimeSec;
    uint32_t              minRestartDelaySec;
    float                 startThresholdPct;
    float                 stopThresholdPct;
    bool                  hasMaxRuntime;
    bool                  hasMinRestart;
    bool                  hasThresholds;
    uint8_t               targetWifiMode;
    char                  staSsid[33];
    char                  staPassword[65];  // Wiped immediately after Core 0 handoff!
    char                  reason[32];
};

struct CommandResultRecord {
    uint32_t             numericId;
    char                 commandId[20];
    GatewayCommandType   type;
    GatewayCommandSource source;
    GatewayCommandState  state;
    hal::TimeMs          createdAtMs;
    hal::TimeMs          updatedAtMs;
    uint32_t             configRevision;
    char                 rejectionReason[48];
    char                 detail[48];
    bool                 broadcastPending;
};

struct CommandSubmitOutcome {
    bool                accepted;
    uint16_t            httpStatus;
    uint32_t            numericId;
    char                commandId[20];
    GatewayCommandState state;
    const char*         errorCode;
    const char*         message;
};

}  // namespace commands
}  // namespace tankview

#endif  // TANKVIEW_COMMAND_TYPES_H
