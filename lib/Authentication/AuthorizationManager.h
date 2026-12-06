#ifndef TANKVIEW_AUTHORIZATION_MANAGER_H
#define TANKVIEW_AUTHORIZATION_MANAGER_H

#include <stdint.h>

#include "ApiTypes.h"
#include "UserTypes.h"
#include "WebSocketProtocol.h"

namespace tankview {
namespace auth {

// All 22 granular RBAC permissions (Phase 10 Section 11)
enum class Permission : uint8_t {
    PERM_NONE = 0,
    PERM_DEVICE_READ,
    PERM_SENSOR_READ,
    PERM_SENSOR_CONFIGURE,
    PERM_SENSOR_CALIBRATE,
    PERM_PUMP_READ,
    PERM_PUMP_START,
    PERM_PUMP_STOP,
    PERM_PUMP_MODE_CHANGE,
    PERM_PUMP_CONFIGURE,
    PERM_SAFETY_READ,
    PERM_FAULT_ACKNOWLEDGE,
    PERM_FAULT_RESET_REQUEST,
    PERM_HISTORY_READ,
    PERM_STATISTICS_READ,
    PERM_PREDICTION_READ,
    PERM_PREDICTION_RESET,
    PERM_NETWORK_READ,
    PERM_NETWORK_CONFIGURE,
    PERM_SYSTEM_DIAGNOSTICS,
    PERM_USER_MANAGE,
    PERM_SECURITY_CONFIGURE,
    PERM_SECURITY_AUDIT_READ,
    PERM_FIRMWARE_UPDATE,
    PERM_FACTORY_RESET,
    PERM_RECOVERY_MANAGE,
    PERM_COUNT
};

inline const char* permissionToStr(Permission p) {
    switch (p) {
        case Permission::PERM_DEVICE_READ:
            return "DEVICE_READ";
        case Permission::PERM_SENSOR_READ:
            return "SENSOR_READ";
        case Permission::PERM_SENSOR_CONFIGURE:
            return "SENSOR_CONFIGURE";
        case Permission::PERM_SENSOR_CALIBRATE:
            return "SENSOR_CALIBRATE";
        case Permission::PERM_PUMP_READ:
            return "PUMP_READ";
        case Permission::PERM_PUMP_START:
            return "PUMP_START";
        case Permission::PERM_PUMP_STOP:
            return "PUMP_STOP";
        case Permission::PERM_PUMP_MODE_CHANGE:
            return "PUMP_MODE_CHANGE";
        case Permission::PERM_PUMP_CONFIGURE:
            return "PUMP_CONFIGURE";
        case Permission::PERM_SAFETY_READ:
            return "SAFETY_READ";
        case Permission::PERM_FAULT_ACKNOWLEDGE:
            return "FAULT_ACKNOWLEDGE";
        case Permission::PERM_FAULT_RESET_REQUEST:
            return "FAULT_RESET_REQUEST";
        case Permission::PERM_HISTORY_READ:
            return "HISTORY_READ";
        case Permission::PERM_STATISTICS_READ:
            return "STATISTICS_READ";
        case Permission::PERM_PREDICTION_READ:
            return "PREDICTION_READ";
        case Permission::PERM_PREDICTION_RESET:
            return "PREDICTION_RESET";
        case Permission::PERM_NETWORK_READ:
            return "NETWORK_READ";
        case Permission::PERM_NETWORK_CONFIGURE:
            return "NETWORK_CONFIGURE";
        case Permission::PERM_SYSTEM_DIAGNOSTICS:
            return "SYSTEM_DIAGNOSTICS";
        case Permission::PERM_USER_MANAGE:
            return "USER_MANAGE";
        case Permission::PERM_SECURITY_CONFIGURE:
            return "SECURITY_CONFIGURE";
        case Permission::PERM_SECURITY_AUDIT_READ:
            return "SECURITY_AUDIT_READ";
        case Permission::PERM_FIRMWARE_UPDATE:
            return "FIRMWARE_UPDATE";
        case Permission::PERM_FACTORY_RESET:
            return "FACTORY_RESET";
        case Permission::PERM_RECOVERY_MANAGE:
            return "RECOVERY_MANAGE";
        default:
            return "NONE";
    }
}

struct RoutePermissionEntry {
    bool       isPublic;
    bool       requiresCsrf;
    Permission requiredPermission;
};

// Centralized default-deny RBAC permission engine (Phase 10 Sections 11, 19, 21).
// No role may EVER bypass SafetyManager restrictions!
class AuthorizationManager {
public:
    static bool hasPermission(UserRole role, Permission perm);
    static uint32_t getPermissionMask(UserRole role);

    // Explicit REST endpoint permission registry (fails closed for unknown routes!)
    static RoutePermissionEntry lookupRestEndpoint(api::HttpMethod method, const char* path);

    // Explicit WebSocket topic permission registry (all 16 topics)
    static Permission lookupWsTopicPermission(ws::WsTopic topic);

    // True for non-sensitive read-only monitoring topics permitted on unauthenticated /ws/v1 viewers
    static bool isPublicWsTopic(ws::WsTopic topic);
};

}  // namespace auth
}  // namespace tankview

#endif  // TANKVIEW_AUTHORIZATION_MANAGER_H
