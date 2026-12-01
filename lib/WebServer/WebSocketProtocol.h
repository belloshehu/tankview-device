#ifndef TANKVIEW_WEBSOCKET_PROTOCOL_H
#define TANKVIEW_WEBSOCKET_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

#include "AuthTypes.h"

namespace tankview {
namespace ws {

constexpr uint8_t WS_PROTOCOL_VERSION = 1U;
constexpr size_t  WS_MAX_FRAME_SLOT   = 320U;

enum class WsTopic : uint8_t {
    TOPIC_DEVICE_STATUS = 0,
    TOPIC_SENSOR_MEASUREMENT,
    TOPIC_SENSOR_HEALTH,
    TOPIC_SENSOR_SELECTION,
    TOPIC_PUMP_STATUS,
    TOPIC_PUMP_SESSION,
    TOPIC_SAFETY_STATUS,
    TOPIC_FAULT_ACTIVE,
    TOPIC_FAULT_EVENT,
    TOPIC_PREDICTION_STATUS,
    TOPIC_PREDICTION_ESTIMATE,
    TOPIC_NETWORK_STATUS,
    TOPIC_STORAGE_STATUS,
    TOPIC_SYSTEM_HEALTH,
    TOPIC_CONFIGURATION_CHANGED,
    TOPIC_COMMAND_RESULT,
    // Phase 16: Predictive Maintenance & Advanced Fault Diagnostics topics
    TOPIC_DIAGNOSTICS_STATUS,
    TOPIC_DIAGNOSTICS_FINDING,
    TOPIC_DIAGNOSTICS_PERFORMANCE,
    TOPIC_MAINTENANCE_DUE,
    TOPIC_MAINTENANCE_UPDATED,
    TOPIC_COUNT
};

inline const char* wsTopicToStr(WsTopic t) {
    switch (t) {
        case WsTopic::TOPIC_DEVICE_STATUS:
            return "device.status";
        case WsTopic::TOPIC_SENSOR_MEASUREMENT:
            return "sensor.measurement";
        case WsTopic::TOPIC_SENSOR_HEALTH:
            return "sensor.health";
        case WsTopic::TOPIC_SENSOR_SELECTION:
            return "sensor.selection";
        case WsTopic::TOPIC_PUMP_STATUS:
            return "pump.status";
        case WsTopic::TOPIC_PUMP_SESSION:
            return "pump.session";
        case WsTopic::TOPIC_SAFETY_STATUS:
            return "safety.status";
        case WsTopic::TOPIC_FAULT_ACTIVE:
            return "fault.active";
        case WsTopic::TOPIC_FAULT_EVENT:
            return "fault.event";
        case WsTopic::TOPIC_PREDICTION_STATUS:
            return "prediction.status";
        case WsTopic::TOPIC_PREDICTION_ESTIMATE:
            return "prediction.estimate";
        case WsTopic::TOPIC_NETWORK_STATUS:
            return "network.status";
        case WsTopic::TOPIC_STORAGE_STATUS:
            return "storage.status";
        case WsTopic::TOPIC_SYSTEM_HEALTH:
            return "system.health";
        case WsTopic::TOPIC_CONFIGURATION_CHANGED:
            return "configuration.changed";
        case WsTopic::TOPIC_COMMAND_RESULT:
            return "command.result";
        case WsTopic::TOPIC_DIAGNOSTICS_STATUS:
            return "diagnostics.status";
        case WsTopic::TOPIC_DIAGNOSTICS_FINDING:
            return "diagnostics.finding";
        case WsTopic::TOPIC_DIAGNOSTICS_PERFORMANCE:
            return "diagnostics.performance";
        case WsTopic::TOPIC_MAINTENANCE_DUE:
            return "maintenance.due";
        case WsTopic::TOPIC_MAINTENANCE_UPDATED:
            return "maintenance.updated";
        default:
            return "unknown";
    }
}

inline security::EndpointAccessLevel wsTopicAccessLevel(WsTopic t) {
    switch (t) {
        case WsTopic::TOPIC_SYSTEM_HEALTH:
        case WsTopic::TOPIC_STORAGE_STATUS:
        case WsTopic::TOPIC_CONFIGURATION_CHANGED:
            return security::EndpointAccessLevel::ACCESS_ADMINISTRATOR;
        default:
            return security::EndpointAccessLevel::ACCESS_AUTHENTICATED;
    }
}

inline bool parseWsTopic(const char* name, WsTopic& outTopic) {
    if (name == nullptr) {
        return false;
    }
    for (uint8_t i = 0U; i < static_cast<uint8_t>(WsTopic::TOPIC_COUNT); ++i) {
        const WsTopic t = static_cast<WsTopic>(i);
        const char* s   = wsTopicToStr(t);
        size_t k        = 0U;
        while (s[k] != '\0' && name[k] != '\0' && s[k] == name[k]) {
            ++k;
        }
        if (s[k] == '\0' && name[k] == '\0') {
            outTopic = t;
            return true;
        }
    }
    return false;
}

}  // namespace ws
}  // namespace tankview

#endif  // TANKVIEW_WEBSOCKET_PROTOCOL_H
