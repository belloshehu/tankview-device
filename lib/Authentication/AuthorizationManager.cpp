#include "AuthorizationManager.h"

#include <string.h>

namespace tankview {
namespace auth {

namespace {
inline uint32_t bitOf(Permission p) { return 1UL << static_cast<uint8_t>(p); }
}  // namespace

uint32_t AuthorizationManager::getPermissionMask(UserRole role) {
    const uint32_t kViewerMask =
        bitOf(Permission::PERM_DEVICE_READ) | bitOf(Permission::PERM_SENSOR_READ) |
        bitOf(Permission::PERM_PUMP_READ) | bitOf(Permission::PERM_SAFETY_READ) |
        bitOf(Permission::PERM_HISTORY_READ) | bitOf(Permission::PERM_STATISTICS_READ) |
        bitOf(Permission::PERM_PREDICTION_READ);

    const uint32_t kOperatorMask =
        kViewerMask | bitOf(Permission::PERM_PUMP_START) | bitOf(Permission::PERM_PUMP_STOP) |
        bitOf(Permission::PERM_PUMP_MODE_CHANGE) | bitOf(Permission::PERM_FAULT_ACKNOWLEDGE);

    const uint32_t kServiceTechMask =
        kViewerMask | bitOf(Permission::PERM_SENSOR_CALIBRATE) |
        bitOf(Permission::PERM_FAULT_ACKNOWLEDGE) | bitOf(Permission::PERM_FAULT_RESET_REQUEST) |
        bitOf(Permission::PERM_NETWORK_READ) | bitOf(Permission::PERM_SYSTEM_DIAGNOSTICS);

    const uint32_t kAdminMask =
        kOperatorMask | kServiceTechMask | bitOf(Permission::PERM_SENSOR_CONFIGURE) |
        bitOf(Permission::PERM_PUMP_CONFIGURE) | bitOf(Permission::PERM_PREDICTION_RESET) |
        bitOf(Permission::PERM_NETWORK_CONFIGURE) | bitOf(Permission::PERM_USER_MANAGE) |
        bitOf(Permission::PERM_SECURITY_CONFIGURE) | bitOf(Permission::PERM_SECURITY_AUDIT_READ) |
        bitOf(Permission::PERM_FIRMWARE_UPDATE) | bitOf(Permission::PERM_FACTORY_RESET) |
        bitOf(Permission::PERM_RECOVERY_MANAGE);

    switch (role) {
        case UserRole::UROLE_VIEWER:
            return kViewerMask;
        case UserRole::UROLE_OPERATOR:
            return kOperatorMask;
        case UserRole::UROLE_SERVICE_TECHNICIAN:
            return kServiceTechMask;
        case UserRole::UROLE_ADMINISTRATOR:
            return kAdminMask;
        case UserRole::UROLE_NONE:
        default:
            return 0UL;  // Default-deny!
    }
}

bool AuthorizationManager::hasPermission(UserRole role, Permission perm) {
    if (perm == Permission::PERM_NONE || perm >= Permission::PERM_COUNT) {
        return false;
    }
    return (getPermissionMask(role) & bitOf(perm)) != 0UL;
}

RoutePermissionEntry AuthorizationManager::lookupRestEndpoint(api::HttpMethod method,
                                                              const char* path) {
    // Default-deny fail-closed entry
    RoutePermissionEntry deny{false, true, Permission::PERM_SECURITY_CONFIGURE};
    if (path == nullptr || strncmp(path, "/api/v1", 7U) != 0) {
        return deny;
    }
    const char* sub  = path + 7U;
    const bool isMut = (method == api::HttpMethod::HTTP_M_POST ||
                        method == api::HttpMethod::HTTP_M_PUT ||
                        method == api::HttpMethod::HTTP_M_PATCH ||
                        method == api::HttpMethod::HTTP_M_DELETE);

    // Public non-sensitive discovery, domestic home summary & auth bootstrap endpoints
    if (method == api::HttpMethod::HTTP_M_GET &&
        (strcmp(sub, "/device") == 0 || strcmp(sub, "/capabilities") == 0 ||
         strcmp(sub, "/status") == 0 || strcmp(sub, "/public/home") == 0 ||
         strcmp(sub, "/auth/status") == 0 || strcmp(sub, "/auth/setup/status") == 0)) {
        return {true, false, Permission::PERM_DEVICE_READ};
    }
    if (method == api::HttpMethod::HTTP_M_POST &&
        (strcmp(sub, "/auth/login") == 0 || strcmp(sub, "/auth/setup") == 0 ||
         strcmp(sub, "/auth/recovery") == 0 || strcmp(sub, "/auth/ownership-transfer") == 0)) {
        return {true, false, Permission::PERM_NONE};
    }

    // Authenticated self-service auth endpoints
    if (strcmp(sub, "/auth/session") == 0 || strcmp(sub, "/auth/me") == 0 ||
        strcmp(sub, "/auth/csrf") == 0 || strcmp(sub, "/auth/ws-ticket") == 0 ||
        strcmp(sub, "/auth/logout") == 0 || strcmp(sub, "/auth/password/change") == 0 ||
        strcmp(sub, "/auth/sessions") == 0 || strncmp(sub, "/auth/sessions/", 15U) == 0) {
        return {false, isMut, Permission::PERM_DEVICE_READ};
    }

    // User management endpoints (ADMIN only)
    if (strcmp(sub, "/users") == 0 || strncmp(sub, "/users/", 7U) == 0) {
        return {false, isMut, Permission::PERM_USER_MANAGE};
    }

    // Sensors (read-only monitoring is PUBLIC; sensor configuration requires ADMIN)
    if (strcmp(sub, "/sensors") == 0 || strcmp(sub, "/sensors/status") == 0 ||
        (strcmp(sub, "/sensors/selection") == 0 && !isMut)) {
        return {true, false, Permission::PERM_SENSOR_READ};
    }
    if (strcmp(sub, "/sensors/selection") == 0 && isMut) {
        return {false, true, Permission::PERM_SENSOR_CONFIGURE};
    }

    // Calibration (mutations require ADMIN/SERVICE; GET tightened to ADMIN in domestic prod)
    if (strcmp(sub, "/calibration") == 0 ||
        (strncmp(sub, "/calibration/", 13U) == 0 && !isMut)) {
#if TANKVIEW_PROD_BUILD
        return {false, false, Permission::PERM_SENSOR_CALIBRATE};
#else
        return {true, false, Permission::PERM_SENSOR_READ};
#endif
    }
    if (strncmp(sub, "/calibration/", 13U) == 0 && isMut) {
        return {false, true, Permission::PERM_SENSOR_CALIBRATE};
    }

    // Pump & Commands (status PUBLIC; config tightened to ADMIN in domestic prod; mutations protected)
    if (strcmp(sub, "/pump/status") == 0) {
        return {true, false, Permission::PERM_PUMP_READ};
    }
    if (strcmp(sub, "/pump/config") == 0 && !isMut) {
#if TANKVIEW_PROD_BUILD
        return {false, false, Permission::PERM_PUMP_CONFIGURE};
#else
        return {true, false, Permission::PERM_PUMP_READ};
#endif
    }
    if (strcmp(sub, "/pump/start") == 0) {
        return {false, true, Permission::PERM_PUMP_START};
    }
    if (strcmp(sub, "/pump/stop") == 0) {
        return {false, true, Permission::PERM_PUMP_STOP};
    }
    if (strcmp(sub, "/pump/mode") == 0) {
        return {false, true, Permission::PERM_PUMP_MODE_CHANGE};
    }
    if (strcmp(sub, "/pump/config") == 0 && isMut) {
        return {false, true, Permission::PERM_PUMP_CONFIGURE};
    }
    if (strncmp(sub, "/commands/", 10U) == 0) {
        return {false, false, Permission::PERM_PUMP_READ};
    }

    // Config, Display & Redacted Config Backup
    if (strcmp(sub, "/display/config") == 0) {
        return {false, isMut, Permission::PERM_PUMP_CONFIGURE};
    }
    if (strcmp(sub, "/config/backup") == 0 && !isMut) {
        return {false, false, Permission::PERM_SECURITY_CONFIGURE};
    }
    if (strcmp(sub, "/config") == 0) {
#if TANKVIEW_PROD_BUILD
        return {false, isMut, Permission::PERM_PUMP_CONFIGURE};
#else
        return {!isMut, isMut,
                isMut ? Permission::PERM_PUMP_CONFIGURE : Permission::PERM_DEVICE_READ};
#endif
    }

    // Phase 13 Energy Config, Bounded Analytics Summary & Historical Export
    if (strcmp(sub, "/energy/config") == 0) {
#if TANKVIEW_PROD_BUILD
        return {false, isMut, Permission::PERM_PUMP_CONFIGURE};
#else
        return {!isMut, isMut,
                isMut ? Permission::PERM_PUMP_CONFIGURE : Permission::PERM_STATISTICS_READ};
#endif
    }
    if (strcmp(sub, "/analytics/summary") == 0 && !isMut) {
        return {true, false, Permission::PERM_STATISTICS_READ};
    }
    if (strncmp(sub, "/export/", 8U) == 0 && !isMut) {
        return {false, false, Permission::PERM_HISTORY_READ};
    }

    // Safety & Faults (safety summary PUBLIC; detailed fault records tightened to ADMIN in prod)
    if (strcmp(sub, "/safety/status") == 0 || strcmp(sub, "/safety/capabilities") == 0) {
        return {true, false, Permission::PERM_SAFETY_READ};
    }
    if (strcmp(sub, "/faults") == 0 || (strncmp(sub, "/faults/", 8U) == 0 && !isMut)) {
#if TANKVIEW_PROD_BUILD
        return {false, false, Permission::PERM_SYSTEM_DIAGNOSTICS};
#else
        return {true, false, Permission::PERM_SAFETY_READ};
#endif
    }
    if (strcmp(sub, "/faults/acknowledge") == 0) {
        return {false, true, Permission::PERM_FAULT_ACKNOWLEDGE};
    }
    if (strcmp(sub, "/faults/reset") == 0) {
        return {false, true, Permission::PERM_FAULT_RESET_REQUEST};
    }

    // History, Statistics & Predictions (detailed history tightened to ADMIN in domestic prod)
    if (strncmp(sub, "/history/", 9U) == 0) {
#if TANKVIEW_PROD_BUILD
        return {false, false, Permission::PERM_HISTORY_READ};
#else
        return {true, false, Permission::PERM_HISTORY_READ};
#endif
    }
    if (strcmp(sub, "/statistics") == 0 || strncmp(sub, "/statistics/", 12U) == 0) {
        return {true, false, Permission::PERM_STATISTICS_READ};
    }
    if (strcmp(sub, "/predictions/reset") == 0) {
        return {false, true, Permission::PERM_PREDICTION_RESET};
    }
    if (strcmp(sub, "/predictions") == 0 || strncmp(sub, "/predictions/", 13U) == 0) {
        return {true, false, Permission::PERM_PREDICTION_READ};
    }

    // Network
    if (strncmp(sub, "/network/", 9U) == 0) {
        return {false, isMut,
                isMut ? Permission::PERM_NETWORK_CONFIGURE : Permission::PERM_NETWORK_READ};
    }

    // Phase 16: Predictive Maintenance & Advanced Fault Diagnostics (tightened to ADMIN in prod)
    if (strncmp(sub, "/diagnostics/findings/", 22U) == 0 && isMut) {
        return {false, true, Permission::PERM_FAULT_ACKNOWLEDGE};
    }
    if (strncmp(sub, "/diagnostics/", 13U) == 0 && !isMut) {
#if TANKVIEW_PROD_BUILD
        return {false, false, Permission::PERM_SYSTEM_DIAGNOSTICS};
#else
        return {true, false, Permission::PERM_PREDICTION_READ};
#endif
    }
    if (strncmp(sub, "/maintenance/", 13U) == 0) {
#if TANKVIEW_PROD_BUILD
        return {false, isMut,
                isMut ? Permission::PERM_FAULT_ACKNOWLEDGE : Permission::PERM_SYSTEM_DIAGNOSTICS};
#else
        return {!isMut, isMut,
                isMut ? Permission::PERM_FAULT_ACKNOWLEDGE : Permission::PERM_PREDICTION_READ};
#endif
    }

    // Phase 17: Signed OTA Firmware Update, Factory Reset, Recovery & Security Posture (ADMIN/DIAG only)
    if (strcmp(sub, "/firmware/status") == 0 && !isMut) {
        return {false, false, Permission::PERM_SYSTEM_DIAGNOSTICS};
    }
    if (strncmp(sub, "/firmware/", 10U) == 0 && isMut) {
        return {false, true, Permission::PERM_FIRMWARE_UPDATE};
    }
    if (strcmp(sub, "/system/factory-reset") == 0 && isMut) {
        return {false, true, Permission::PERM_FACTORY_RESET};
    }
    if (strncmp(sub, "/system/recovery", 16U) == 0) {
        return {false, isMut,
                isMut ? Permission::PERM_RECOVERY_MANAGE : Permission::PERM_SYSTEM_DIAGNOSTICS};
    }
    if (strcmp(sub, "/security/status") == 0 && !isMut) {
        return {false, false, Permission::PERM_SYSTEM_DIAGNOSTICS};
    }
    if (strncmp(sub, "/security/tls", 13U) == 0) {
        return {false, isMut, Permission::PERM_SECURITY_CONFIGURE};
    }

    // System diagnostics, Operating Profile & Security Audit
    if (strcmp(sub, "/system/time") == 0 && !isMut) {
        return {true, false, Permission::PERM_DEVICE_READ};
    }
    if (strcmp(sub, "/system/profile") == 0) {
        return {false, isMut,
                isMut ? Permission::PERM_SECURITY_CONFIGURE : Permission::PERM_SYSTEM_DIAGNOSTICS};
    }
    if (strncmp(sub, "/system/", 8U) == 0) {
        return {false, false, Permission::PERM_SYSTEM_DIAGNOSTICS};
    }
    if (strcmp(sub, "/security/audit") == 0) {
        return {false, false, Permission::PERM_SECURITY_AUDIT_READ};
    }

    return deny;
}

Permission AuthorizationManager::lookupWsTopicPermission(ws::WsTopic topic) {
    switch (topic) {
        case ws::WsTopic::TOPIC_DEVICE_STATUS:
            return Permission::PERM_DEVICE_READ;
        case ws::WsTopic::TOPIC_SENSOR_MEASUREMENT:
        case ws::WsTopic::TOPIC_SENSOR_HEALTH:
        case ws::WsTopic::TOPIC_SENSOR_SELECTION:
            return Permission::PERM_SENSOR_READ;
        case ws::WsTopic::TOPIC_PUMP_STATUS:
        case ws::WsTopic::TOPIC_PUMP_SESSION:
        case ws::WsTopic::TOPIC_COMMAND_RESULT:
            return Permission::PERM_PUMP_READ;
        case ws::WsTopic::TOPIC_SAFETY_STATUS:
        case ws::WsTopic::TOPIC_FAULT_ACTIVE:
        case ws::WsTopic::TOPIC_FAULT_EVENT:
            return Permission::PERM_SAFETY_READ;
        case ws::WsTopic::TOPIC_PREDICTION_STATUS:
        case ws::WsTopic::TOPIC_PREDICTION_ESTIMATE:
        case ws::WsTopic::TOPIC_DIAGNOSTICS_STATUS:
        case ws::WsTopic::TOPIC_DIAGNOSTICS_FINDING:
        case ws::WsTopic::TOPIC_DIAGNOSTICS_PERFORMANCE:
        case ws::WsTopic::TOPIC_MAINTENANCE_DUE:
        case ws::WsTopic::TOPIC_MAINTENANCE_UPDATED:
            return Permission::PERM_PREDICTION_READ;
        case ws::WsTopic::TOPIC_NETWORK_STATUS:
            return Permission::PERM_NETWORK_READ;
        case ws::WsTopic::TOPIC_STORAGE_STATUS:
        case ws::WsTopic::TOPIC_SYSTEM_HEALTH:
            return Permission::PERM_SYSTEM_DIAGNOSTICS;
        case ws::WsTopic::TOPIC_CONFIGURATION_CHANGED:
            return Permission::PERM_SECURITY_CONFIGURE;
        default:
            return Permission::PERM_SECURITY_CONFIGURE;
    }
}

bool AuthorizationManager::isPublicWsTopic(ws::WsTopic topic) {
    switch (topic) {
        case ws::WsTopic::TOPIC_DEVICE_STATUS:
        case ws::WsTopic::TOPIC_SENSOR_MEASUREMENT:
        case ws::WsTopic::TOPIC_SENSOR_HEALTH:
        case ws::WsTopic::TOPIC_SENSOR_SELECTION:
        case ws::WsTopic::TOPIC_PUMP_STATUS:
        case ws::WsTopic::TOPIC_PUMP_SESSION:
        case ws::WsTopic::TOPIC_SAFETY_STATUS:
        case ws::WsTopic::TOPIC_FAULT_ACTIVE:
        case ws::WsTopic::TOPIC_FAULT_EVENT:
        case ws::WsTopic::TOPIC_PREDICTION_STATUS:
        case ws::WsTopic::TOPIC_PREDICTION_ESTIMATE:
        case ws::WsTopic::TOPIC_DIAGNOSTICS_STATUS:
        case ws::WsTopic::TOPIC_DIAGNOSTICS_FINDING:
        case ws::WsTopic::TOPIC_DIAGNOSTICS_PERFORMANCE:
        case ws::WsTopic::TOPIC_MAINTENANCE_DUE:
        case ws::WsTopic::TOPIC_MAINTENANCE_UPDATED:
            return true;
        case ws::WsTopic::TOPIC_COMMAND_RESULT:
        case ws::WsTopic::TOPIC_NETWORK_STATUS:
        case ws::WsTopic::TOPIC_STORAGE_STATUS:
        case ws::WsTopic::TOPIC_SYSTEM_HEALTH:
        case ws::WsTopic::TOPIC_CONFIGURATION_CHANGED:
        default:
            return false;
    }
}

}  // namespace auth
}  // namespace tankview
