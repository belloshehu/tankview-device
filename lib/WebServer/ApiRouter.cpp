#include "ApiRouter.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ApiResponse.h"
#include "AuthenticationManager.h"
#include "CommandGateway.h"
#include "DeviceIdentity.h"
#include "DisplayManager.h"
#include "DomesticFaultTranslator.h"
#include "HalInterfaces.h"
#include "PredictionEngine.h"
#include "PumpController.h"
#include "RateLimiter.h"
#include "SafetyManager.h"
#include "SecurityMiddleware.h"
#include "SensorConfigurationService.h"
#include "SensorManager.h"
#include "StorageManager.h"
#include "TelemetryService.h"
#include "TimeService.h"
#include "WiFiManager.h"
#include "feature_config.h"
#include "version.h"

namespace tankview {
namespace api {

#if !ENABLE_WEB_READONLY_MONITOR
namespace {

bool isContentTypeJson(const char* ct) {
    if (ct == nullptr || ct[0] == '\0') {
        return false;
    }
    return strncmp(ct, "application/json", 16U) == 0;
}

const char* tankGeometryToApiStr(tank::TankGeometryType g) {
    switch (g) {
        case tank::TankGeometryType::VERTICAL_CYLINDER:
            return "VERTICAL_CYLINDER";
        case tank::TankGeometryType::RECTANGULAR:
            return "RECTANGULAR";
        case tank::TankGeometryType::HORIZONTAL_CYLINDER:
            return "HORIZONTAL_CYLINDER";
        case tank::TankGeometryType::CUSTOM_LOOKUP_TABLE:
            return "CUSTOM_LOOKUP_TABLE";
        case tank::TankGeometryType::UNCONFIGURED:
        default:
            return "UNCONFIGURED";
    }
}

const char* floatControlModeToApiStr(sensors::FloatControlMode m) {
    switch (m) {
        case sensors::FloatControlMode::CABLE_HYSTERESIS:
            return "CABLE_HYSTERESIS";
        case sensors::FloatControlMode::FIXED_HIGH_LEVEL:
            return "FIXED_HIGH_LEVEL";
        case sensors::FloatControlMode::FIXED_LOW_LEVEL:
            return "FIXED_LOW_LEVEL";
        case sensors::FloatControlMode::SUPPLEMENTARY:
            return "SUPPLEMENTARY";
        default:
            return "UNKNOWN";
    }
}

const char* floatRoleToApiStr(sensors::FloatSwitchRole r) {
    switch (r) {
        case sensors::FloatSwitchRole::PRIMARY_THRESHOLD:
            return "PRIMARY_THRESHOLD";
        case sensors::FloatSwitchRole::SECONDARY_THRESHOLD:
            return "SECONDARY_THRESHOLD";
        case sensors::FloatSwitchRole::HIGH_LEVEL:
            return "HIGH_LEVEL";
        case sensors::FloatSwitchRole::LOW_LEVEL:
            return "LOW_LEVEL";
        case sensors::FloatSwitchRole::SOURCE_WATER:
            return "SOURCE_WATER";
        default:
            return "UNKNOWN";
    }
}

}  // namespace
#endif  // !ENABLE_WEB_READONLY_MONITOR

ApiRouter::ApiRouter(const ApiServiceDeps& deps)
    : deps_(deps),
#if !ENABLE_WEB_READONLY_MONITOR
      calSession_{},
      calSessionSeq_(0UL),
#if ENABLE_HISTORICAL_ANALYTICS
      energyConfig_(stats::EnergyEstimationConfig::createDefault()),
#else
      energyConfig_{},
#endif
#endif
      totalRequests_(0UL),
      validationErrors_(0UL) {
#if !ENABLE_WEB_READONLY_MONITOR
    memset(histChunk_, 0, sizeof(histChunk_));
#endif
}

bool ApiRouter::isCalibrationSessionActive() const {
#if ENABLE_WEB_READONLY_MONITOR
    return false;
#else
    if (!calSession_.active || deps_.clock == nullptr) {
        return false;
    }
    const hal::TimeMs nowMs = deps_.clock->millis();
    return static_cast<int32_t>(nowMs - calSession_.expiresAtMs) < 0;
#endif
}

uint32_t ApiRouter::getCurrentConfigRevision() const {
    if (deps_.configService != nullptr) {
        return deps_.configService->getConfigRevision();
    }
    if (deps_.telemetry != nullptr) {
        return deps_.telemetry->getSnapshot().configRevision;
    }
    return 1UL;
}

bool ApiRouter::ensureAuthAndRate(const ApiRequest& req, ApiResponse& resp,
                                  security::EndpointAccessLevel level, bool isMutation,
                                  ratelimit::RateLimitCategory rlCat,
                                  security::AuthContext& outAuth) {
    const char* reqId = req.identity.requestId;
    if (deps_.rateLimiter != nullptr) {
        const ratelimit::RateLimitResult rl =
            deps_.rateLimiter->checkAndConsume(req.identity.clientIp, rlCat);
        if (!rl.allowed) {
            resp.retryAfterSec = rl.retryAfterSec;
            if (deps_.security != nullptr) {
                deps_.security->logSecurityEvent(security::SecurityEventType::SEC_EVT_RATE_LIMITED,
                                                 req.identity.clientIp, req.path,
                                                 "rate_limit_exceeded");
            }
            ApiResponseHelper::writeError(resp, 429U, "RATE_LIMITED",
                                          "Request rate limit exceeded", reqId,
                                          "retry_after_window");
            return false;
        }
    }

    if (deps_.security == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "SECURITY_UNAVAILABLE",
                                      "Security middleware unavailable", reqId);
        return false;
    }

    // Phase 10 DEC-SEC-01: fail closed on protected endpoints if HTTPS is unavailable in production
    if (deps_.authManager != nullptr && level != security::EndpointAccessLevel::ACCESS_PUBLIC &&
        !deps_.authManager->getTransportSecurity().areAuthenticatedEndpointsPermitted()) {
        ApiResponseHelper::writeError(resp, 503U, "TRANSPORT_SECURITY_REQUIRED",
                                      "HTTPS/TLS provisioning is required for authenticated endpoints",
                                      reqId, "no_plaintext_downgrade");
        return false;
    }

    outAuth = deps_.security->authenticateRequest(req.identity);

    // Phase 10 granular 22-permission RBAC enforcement when AuthenticationManager is active
    if (deps_.authManager != nullptr && !outAuth.isMockAuth &&
        level != security::EndpointAccessLevel::ACCESS_PUBLIC) {
        if (!deps_.security->isOriginAllowed(req.identity.origin, level)) {
            deps_.authManager->getAuditService().recordEvent(
                auth::SecurityAuditEventType::AUDIT_UNAUTHORIZED_API, outAuth.userId, "rest", false,
                "origin_rejected");
            ApiResponseHelper::writeError(resp, 403U, "ORIGIN_REJECTED", "Origin not permitted",
                                          reqId, "origin_rejected");
            return false;
        }
        if (!outAuth.authenticated || outAuth.role == security::AuthRole::ROLE_NONE) {
            deps_.authManager->getAuditService().recordEvent(
                auth::SecurityAuditEventType::AUDIT_UNAUTHORIZED_API, 0UL, "rest", false,
                "authentication_required");
            ApiResponseHelper::writeError(resp, 401U, "UNAUTHORIZED", "Authentication required",
                                          reqId, "authentication_required");
            return false;
        }
        const auth::RoutePermissionEntry rpe =
            auth::AuthorizationManager::lookupRestEndpoint(req.method, req.path);
        const auth::UserRole ur =
            auth::AuthenticationManager::mapSecurityRoleToUserRole(outAuth.role);
        if (!rpe.isPublic && !auth::AuthorizationManager::hasPermission(ur, rpe.requiredPermission)) {
            deps_.authManager->getAuditService().recordEvent(
                auth::SecurityAuditEventType::AUDIT_UNAUTHORIZED_API, outAuth.userId, "rest", false,
                auth::permissionToStr(rpe.requiredPermission));
            ApiResponseHelper::writeError(resp, 403U, "PERMISSION_DENIED",
                                          "Insufficient role permission", reqId,
                                          auth::permissionToStr(rpe.requiredPermission));
            return false;
        }
        if ((isMutation || rpe.requiresCsrf) && outAuth.cookieAuth && !outAuth.csrfVerified) {
            deps_.authManager->getAuditService().recordEvent(
                auth::SecurityAuditEventType::AUDIT_UNAUTHORIZED_API, outAuth.userId, "rest", false,
                "csrf_failed");
            ApiResponseHelper::writeError(resp, 403U, "CSRF_FAILED",
                                          "Valid CSRF token and trusted Origin required", reqId,
                                          "csrf_validation_failed");
            return false;
        }
        // Phase 18.1: Mandatory initial password change gate — temporary factory session cannot
        // control the pump or modify configuration until the administrator sets a new password!
        if (outAuth.mustChangePassword) {
            const bool allowedDuringPwChange =
                (strcmp(req.path, "/api/v1/auth/password/change") == 0) ||
                (strcmp(req.path, "/api/v1/auth/logout") == 0) ||
                (strcmp(req.path, "/api/v1/auth/me") == 0) ||
                (strcmp(req.path, "/api/v1/auth/session") == 0) ||
                (strcmp(req.path, "/api/v1/auth/csrf") == 0) ||
                (strcmp(req.path, "/api/v1/auth/status") == 0) ||
                (strcmp(req.path, "/api/v1/auth/setup/status") == 0);
            if (!allowedDuringPwChange) {
                deps_.authManager->getAuditService().recordEvent(
                    auth::SecurityAuditEventType::AUDIT_UNAUTHORIZED_API, outAuth.userId, "rest",
                    false, "password_change_required");
                ApiResponseHelper::writeError(
                    resp, 403U, "PASSWORD_CHANGE_REQUIRED",
                    "Change the temporary administrator password before using this control", reqId,
                    "factory_password_must_change");
                return false;
            }
        }
    } else {
        const security::AuthDecision dec =
            deps_.security->authorize(outAuth, level, isMutation, req.path, req.identity.origin);
        if (!dec.allowed) {
            const char* code = (dec.httpStatus == 401U) ? "UNAUTHORIZED" : "FORBIDDEN";
            ApiResponseHelper::writeError(
                resp, dec.httpStatus, code,
                (dec.httpStatus == 401U) ? "Authentication required" : "Access forbidden", reqId,
                dec.reason);
            return false;
        }
    }

    if (req.identity.origin[0] != '\0') {
        resp.corsEchoOrigin = true;
        strncpy(resp.allowedOrigin, req.identity.origin, sizeof(resp.allowedOrigin) - 1U);
    }
    return true;
}

#if !ENABLE_WEB_READONLY_MONITOR
bool ApiRouter::validateJsonBody(const ApiRequest& req, ApiResponse& resp, const char* reqId) {
    if (req.payloadTooLarge || req.bodyLen > app_config::HTTP_MAX_REQUEST_BODY_BYTES) {
        ++validationErrors_;
        ApiResponseHelper::writeError(resp, 413U, "PAYLOAD_TOO_LARGE",
                                      "Request payload exceeds 2048 byte limit", reqId);
        return false;
    }
    if (!isContentTypeJson(req.contentType)) {
        ++validationErrors_;
        ApiResponseHelper::writeError(resp, 400U, "INVALID_CONTENT_TYPE",
                                      "Content-Type must be application/json", reqId);
        return false;
    }
    const JsonParser::ParseStatus st = JsonParser::validateObject(req.body, req.bodyLen);
    if (st != JsonParser::ParseStatus::JSON_OK) {
        ++validationErrors_;
        if (deps_.rateLimiter != nullptr) {
            deps_.rateLimiter->checkAndConsume(req.identity.clientIp,
                                               ratelimit::RateLimitCategory::RL_MALFORMED_REQUEST);
        }
        if (deps_.security != nullptr) {
            deps_.security->logSecurityEvent(
                security::SecurityEventType::SEC_EVT_MALFORMED_REQUEST, req.identity.clientIp,
                req.path,
                (st == JsonParser::ParseStatus::JSON_NON_FINITE_NUMBER) ? "non_finite_number"
                                                                        : "malformed_json");
        }
        const char* detail = (st == JsonParser::ParseStatus::JSON_NON_FINITE_NUMBER)
                                 ? "non_finite_number"
                                 : "invalid_json_object";
        ApiResponseHelper::writeError(resp, 400U, "MALFORMED_JSON",
                                      "Request body is not a valid JSON object", reqId, detail);
        return false;
    }
    return true;
}

bool ApiRouter::checkConfigRevision(const char* body, size_t bodyLen, ApiResponse& resp,
                                    const char* reqId, uint32_t& outRev) const {
    outRev = 0U;
    if (!JsonParser::hasKey(body, bodyLen, "configurationRevision")) {
        return true;
    }
    if (JsonParser::getUInt(body, bodyLen, "configurationRevision", outRev) !=
        JsonParser::ParseStatus::JSON_OK) {
        ApiResponseHelper::writeError(resp, 422U, "INVALID_FIELD_TYPE",
                                      "configurationRevision must be an unsigned integer", reqId);
        return false;
    }
    const uint32_t current = getCurrentConfigRevision();
    if (outRev != 0U && outRev != current) {
        ApiResponseHelper::writeError(resp, 409U, "CONFIG_REVISION_CONFLICT",
                                      "Stale configurationRevision supplied", reqId,
                                      "revision_mismatch");
        return false;
    }
    return true;
}
#endif  // !ENABLE_WEB_READONLY_MONITOR

void ApiRouter::handleRequest(const ApiRequest& req, ApiResponse& resp) {
    ++totalRequests_;
    const char* p     = req.path;
    const char* reqId = req.identity.requestId;

    if (req.payloadTooLarge) {
        ApiResponseHelper::writeError(resp, 413U, "PAYLOAD_TOO_LARGE",
                                      "Request body exceeds maximum permitted size", reqId);
        return;
    }

    // Enforce /api/v1 namespace prefix
    if (strncmp(p, "/api/v1", 7U) != 0) {
        ApiResponseHelper::writeError(resp, 404U, "ENDPOINT_NOT_FOUND",
                                      "Requested API path does not exist", reqId);
        return;
    }

    // CORS preflight (restrictive — never wildcard '*')
    if (req.method == HttpMethod::HTTP_M_OPTIONS) {
        if (deps_.security != nullptr &&
            deps_.security->isOriginAllowed(req.identity.origin,
                                            security::EndpointAccessLevel::ACCESS_PUBLIC)) {
            resp.httpStatus     = 200U;
            resp.contentType    = "text/plain";
            resp.bodyLen        = 0U;
            resp.corsEchoOrigin = (req.identity.origin[0] != '\0');
            strncpy(resp.allowedOrigin, req.identity.origin, sizeof(resp.allowedOrigin) - 1U);
            return;
        }
        ApiResponseHelper::writeError(resp, 403U, "ORIGIN_REJECTED", "Origin not permitted", reqId);
        return;
    }

    security::AuthContext auth{};
    const char* sub = p + 7U;  // Part after "/api/v1"

#if ENABLE_WEB_READONLY_MONITOR
    // Strictly read-only production web monitoring surface:
    // ONLY GET /api/v1/public/status is permitted over HTTP. All pump control, configuration,
    // calibration, auth, OTA, and diagnostic operations are disabled on HTTP (managed via BLE/GLCD).
    if (req.method != HttpMethod::HTTP_M_GET) {
        ApiResponseHelper::writeError(resp, 405U, "READ_ONLY_INTERFACE",
                                      "Web interface is strictly read-only", reqId);
        return;
    }
    if (strcmp(sub, "/public/status") == 0) {
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetPublicStatus(req, resp);
        }
        return;
    }
    ApiResponseHelper::writeError(resp, 404U, "ENDPOINT_NOT_FOUND",
                                  "Requested /api/v1 route is not available", reqId);
    return;
#else
    // Phase 10 Authentication, User Management, Recovery & Security Audit routes
    if (dispatchAuthAndUserRoutes(sub, req, resp)) {
        return;
    }

    // Phase 16 Predictive Maintenance & Advanced Fault Diagnostics routes
    if (dispatchDiagnosticsAndMaintenanceRoutes(sub, req, resp)) {
        return;
    }

    // Phase 17 Firmware Update, Recovery, Factory Reset & Security Posture routes
    if (dispatchFirmwareAndSecurityRoutes(sub, req, resp)) {
        return;
    }

    // ------------------------------------------------------------------------
    // Section 9: Device Information Endpoints (PUBLIC non-sensitive discovery)
    // ------------------------------------------------------------------------
    if (strcmp(sub, "/device") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetDevice(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/capabilities") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetCapabilities(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/status") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetStatus(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/public/home") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetPublicHome(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/public/status") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetPublicStatus(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/display/config") == 0) {
        if (req.method == HttpMethod::HTTP_M_GET) {
            if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR,
                                  false, ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
                handleGetDisplayConfig(req, resp);
            }
            return;
        }
        if (req.method == HttpMethod::HTTP_M_PUT) {
            if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR,
                                  true, ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
                handlePutDisplayConfig(req, resp, auth);
            }
            return;
        }
        ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET or PUT", reqId);
        return;
    }

    // ------------------------------------------------------------------------
    // Section 10: Sensor Endpoints (read-only monitoring is PUBLIC)
    // ------------------------------------------------------------------------
    if (strcmp(sub, "/sensors") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetSensors(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/sensors/status") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetSensorsStatus(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/sensors/selection") == 0) {
        if (req.method == HttpMethod::HTTP_M_GET) {
            if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC,
                                  false, ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
                handleGetSensorsSelection(req, resp);
            }
            return;
        }
        if (req.method == HttpMethod::HTTP_M_PUT) {
            if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR,
                                  true, ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
                handlePutSensorsSelection(req, resp, auth);
            }
            return;
        }
        ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET or PUT", reqId);
        return;
    }

    // ------------------------------------------------------------------------
    // Section 11: Pump Endpoints (status/config GET is PUBLIC; control stays authenticated)
    // ------------------------------------------------------------------------
    if (strcmp(sub, "/pump/status") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetPumpStatus(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/pump/config") == 0) {
        if (req.method == HttpMethod::HTTP_M_GET) {
#if TANKVIEW_PROD_BUILD
            const auto cfgAccess = security::EndpointAccessLevel::ACCESS_ADMINISTRATOR;
#else
            const auto cfgAccess = security::EndpointAccessLevel::ACCESS_PUBLIC;
#endif
            if (ensureAuthAndRate(req, resp, cfgAccess,
                                  false, ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
                handleGetPumpConfig(req, resp);
            }
            return;
        }
        if (req.method == HttpMethod::HTTP_M_PATCH) {
            if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR,
                                  true, ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
                handlePatchPumpConfig(req, resp, auth);
            }
            return;
        }
        ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET or PATCH", reqId);
        return;
    }
    if (strcmp(sub, "/pump/start") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR, true,
                              ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            handlePostPumpStart(req, resp, auth);
        }
        return;
    }
    if (strcmp(sub, "/pump/stop") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED, true,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handlePostPumpStop(req, resp, auth);
        }
        return;
    }
    if (strcmp(sub, "/pump/mode") == 0) {
        if (req.method != HttpMethod::HTTP_M_PUT) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use PUT", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR, true,
                              ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            handlePutPumpMode(req, resp, auth);
        }
        return;
    }

    // ------------------------------------------------------------------------
    // Section 13: Asynchronous Command Results
    // ------------------------------------------------------------------------
    if (strncmp(sub, "/commands/", 10U) == 0 && sub[10] != '\0') {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetCommandById(req, resp, sub + 10U);
        }
        return;
    }

    // ------------------------------------------------------------------------
    // Section 14: Configuration, Energy & Sanitized Backup Endpoints
    // ------------------------------------------------------------------------
    if (strcmp(sub, "/config") == 0) {
        if (req.method == HttpMethod::HTTP_M_GET) {
#if TANKVIEW_PROD_BUILD
            const auto cfgAccess = security::EndpointAccessLevel::ACCESS_ADMINISTRATOR;
#else
            const auto cfgAccess = security::EndpointAccessLevel::ACCESS_PUBLIC;
#endif
            if (ensureAuthAndRate(req, resp, cfgAccess,
                                  false, ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
                handleGetConfig(req, resp);
            }
            return;
        }
        if (req.method == HttpMethod::HTTP_M_PATCH) {
            if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR,
                                  true, ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
                handlePatchConfig(req, resp, auth);
            }
            return;
        }
        ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET or PATCH", reqId);
        return;
    }
    if (strcmp(sub, "/config/backup") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR, false,
                              ratelimit::RateLimitCategory::RL_HISTORY_QUERY, auth)) {
            handleGetConfigBackup(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/energy/config") == 0) {
        if (req.method == HttpMethod::HTTP_M_GET) {
#if TANKVIEW_PROD_BUILD
            const auto cfgAccess = security::EndpointAccessLevel::ACCESS_ADMINISTRATOR;
#else
            const auto cfgAccess = security::EndpointAccessLevel::ACCESS_PUBLIC;
#endif
            if (ensureAuthAndRate(req, resp, cfgAccess,
                                  false, ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
                handleGetEnergyConfig(req, resp);
            }
            return;
        }
        if (req.method == HttpMethod::HTTP_M_PATCH) {
            if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR,
                                  true, ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
                handlePatchEnergyConfig(req, resp);
            }
            return;
        }
        ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET or PATCH", reqId);
        return;
    }

    // ------------------------------------------------------------------------
    // Section 15: Calibration Endpoints (tightened to ADMIN in domestic prod)
    // ------------------------------------------------------------------------
    if (strcmp(sub, "/calibration") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
#if TANKVIEW_PROD_BUILD
        const auto calReadAccess = security::EndpointAccessLevel::ACCESS_ADMINISTRATOR;
#else
        const auto calReadAccess = security::EndpointAccessLevel::ACCESS_PUBLIC;
#endif
        if (ensureAuthAndRate(req, resp, calReadAccess, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetCalibrationAll(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/calibration/preview") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
#if TANKVIEW_PROD_BUILD
        const auto calReadAccess = security::EndpointAccessLevel::ACCESS_ADMINISTRATOR;
#else
        const auto calReadAccess = security::EndpointAccessLevel::ACCESS_PUBLIC;
#endif
        if (ensureAuthAndRate(req, resp, calReadAccess, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetCalibrationPreview(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/calibration/start") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR, true,
                              ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            handlePostCalibrationStart(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/calibration/sample") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR, true,
                              ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            handlePostCalibrationSample(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/calibration/commit") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR, true,
                              ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            handlePostCalibrationCommit(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/calibration/cancel") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR, true,
                              ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            handlePostCalibrationCancel(req, resp);
        }
        return;
    }
    if (strncmp(sub, "/calibration/", 13U) == 0 && sub[13] != '\0') {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
#if TANKVIEW_PROD_BUILD
        const auto calReadAccess = security::EndpointAccessLevel::ACCESS_ADMINISTRATOR;
#else
        const auto calReadAccess = security::EndpointAccessLevel::ACCESS_PUBLIC;
#endif
        if (ensureAuthAndRate(req, resp, calReadAccess, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetCalibrationSensor(req, resp, sub + 13U);
        }
        return;
    }

    // ------------------------------------------------------------------------
    // Sections 16-17: Safety & Fault Management Endpoints (read-only PUBLIC; ack/reset protected)
    // ------------------------------------------------------------------------
    if (strcmp(sub, "/safety/status") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetSafetyStatus(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/safety/capabilities") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetSafetyCapabilities(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/faults") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
#if TANKVIEW_PROD_BUILD
        const auto faultReadAccess = security::EndpointAccessLevel::ACCESS_ADMINISTRATOR;
#else
        const auto faultReadAccess = security::EndpointAccessLevel::ACCESS_PUBLIC;
#endif
        if (ensureAuthAndRate(req, resp, faultReadAccess, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetFaults(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/faults/acknowledge") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED, true,
                              ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            handlePostFaultAck(req, resp, auth);
        }
        return;
    }
    if (strcmp(sub, "/faults/reset") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR, true,
                              ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            handlePostFaultReset(req, resp, auth);
        }
        return;
    }
    if (strncmp(sub, "/faults/", 8U) == 0 && sub[8] != '\0') {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
#if TANKVIEW_PROD_BUILD
        const auto faultReadAccess = security::EndpointAccessLevel::ACCESS_ADMINISTRATOR;
#else
        const auto faultReadAccess = security::EndpointAccessLevel::ACCESS_PUBLIC;
#endif
        if (ensureAuthAndRate(req, resp, faultReadAccess, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            char* endPtr          = nullptr;
            const unsigned long f = strtoul(sub + 8U, &endPtr, 10);
            if (endPtr == sub + 8U || *endPtr != '\0') {
                ApiResponseHelper::writeError(resp, 400U, "INVALID_FAULT_ID",
                                              "Fault identifier must be numeric", reqId);
                return;
            }
            handleGetFaultById(req, resp, static_cast<uint32_t>(f));
        }
        return;
    }

    // ------------------------------------------------------------------------
    // Sections 18-22: History, Statistics, Predictions, Network & System
    // ------------------------------------------------------------------------
    if (strncmp(sub, "/history/", 9U) == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        storage::HistoricalRecordType hType = storage::HistoricalRecordType::NONE;
        if (strcmp(sub + 9U, "sessions") == 0) {
            hType = storage::HistoricalRecordType::PUMP_SESSION;
        } else if (strcmp(sub + 9U, "levels") == 0) {
            hType = storage::HistoricalRecordType::WATER_LEVEL;
        } else if (strcmp(sub + 9U, "float-transitions") == 0) {
            hType = storage::HistoricalRecordType::FLOAT_TRANSITION;
        } else if (strcmp(sub + 9U, "observations") == 0) {
            hType = storage::HistoricalRecordType::CONSUMPTION_OBSERVATION;
        } else if (strcmp(sub + 9U, "faults") == 0) {
            hType = storage::HistoricalRecordType::FAULT_RECORD;
        }
        if (hType == storage::HistoricalRecordType::NONE) {
            ApiResponseHelper::writeError(resp, 404U, "ENDPOINT_NOT_FOUND",
                                          "Unknown history collection", reqId);
            return;
        }
#if TANKVIEW_PROD_BUILD
        const auto histReadAccess = security::EndpointAccessLevel::ACCESS_ADMINISTRATOR;
#else
        const auto histReadAccess = security::EndpointAccessLevel::ACCESS_PUBLIC;
#endif
        if (ensureAuthAndRate(req, resp, histReadAccess, false,
                              ratelimit::RateLimitCategory::RL_HISTORY_QUERY, auth)) {
            handleGetHistory(req, resp, hType);
        }
        return;
    }

    if (strcmp(sub, "/statistics") == 0 || strcmp(sub, "/statistics/pump") == 0 ||
        strcmp(sub, "/statistics/water") == 0 || strcmp(sub, "/statistics/faults") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            const char* cat = (strlen(sub) > 11U) ? (sub + 12U) : "all";
            handleGetStatistics(req, resp, cat);
        }
        return;
    }

    if (strcmp(sub, "/analytics/summary") == 0) {
#if ENABLE_HISTORICAL_ANALYTICS
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, false,
                              ratelimit::RateLimitCategory::RL_HISTORY_QUERY, auth)) {
            handleGetAnalyticsSummary(req, resp);
        }
#else
        ApiResponseHelper::writeError(resp, 501U, "FEATURE_DISABLED",
                                      "Historical analytics disabled in this firmware profile",
                                      reqId);
#endif
        return;
    }

    if (strncmp(sub, "/export/", 8U) == 0) {
#if ENABLE_HISTORICAL_EXPORT
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        storage::HistoricalRecordType eType = storage::HistoricalRecordType::NONE;
        if (strcmp(sub + 8U, "sessions") == 0) {
            eType = storage::HistoricalRecordType::PUMP_SESSION;
        } else if (strcmp(sub + 8U, "levels") == 0) {
            eType = storage::HistoricalRecordType::WATER_LEVEL;
        } else if (strcmp(sub + 8U, "float-transitions") == 0) {
            eType = storage::HistoricalRecordType::FLOAT_TRANSITION;
        } else if (strcmp(sub + 8U, "observations") == 0) {
            eType = storage::HistoricalRecordType::CONSUMPTION_OBSERVATION;
        } else if (strcmp(sub + 8U, "faults") == 0) {
            eType = storage::HistoricalRecordType::FAULT_RECORD;
        }
        if (eType == storage::HistoricalRecordType::NONE) {
            ApiResponseHelper::writeError(resp, 404U, "ENDPOINT_NOT_FOUND",
                                          "Unknown export collection", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED, false,
                              ratelimit::RateLimitCategory::RL_HISTORY_QUERY, auth)) {
            handleGetExport(req, resp, eType);
        }
#else
        ApiResponseHelper::writeError(resp, 501U, "FEATURE_DISABLED",
                                      "Historical export disabled in this firmware profile", reqId);
#endif
        return;
    }

    if (strcmp(sub, "/predictions") == 0 || strcmp(sub, "/predictions/models") == 0 ||
        strcmp(sub, "/predictions/diagnostics") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            const char* sp = (strlen(sub) > 12U) ? (sub + 13U) : "summary";
            handleGetPredictions(req, resp, sp);
        }
        return;
    }
    if (strcmp(sub, "/predictions/reset") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR, true,
                              ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            handlePostPredictionsReset(req, resp, auth);
        }
        return;
    }

    if (strcmp(sub, "/network/status") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetNetworkStatus(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/network/config") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetNetworkConfig(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/network/scan") == 0) {
        if (req.method == HttpMethod::HTTP_M_GET) {
            if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED,
                                  false, ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
                handleGetNetworkScan(req, resp);
            }
            return;
        }
        if (req.method == HttpMethod::HTTP_M_POST) {
            if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR,
                                  true, ratelimit::RateLimitCategory::RL_WIFI_SCAN, auth)) {
                handlePostNetworkScan(req, resp, auth);
            }
            return;
        }
        ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET or POST", reqId);
        return;
    }
    if (strcmp(sub, "/network/reconnect") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR, true,
                              ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            handlePostNetworkReconnect(req, resp, auth);
        }
        return;
    }
    if (strcmp(sub, "/network/mode") == 0) {
        if (req.method != HttpMethod::HTTP_M_PUT) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use PUT", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR, true,
                              ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            handlePutNetworkMode(req, resp, auth);
        }
        return;
    }

    if (strcmp(sub, "/system/health") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetSystemHealth(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/system/tasks") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetSystemTasks(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/system/storage") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetSystemStorage(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/system/time") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetSystemTime(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/system/resources") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetSystemResources(req, resp);
        }
        return;
    }
    if (strcmp(sub, "/system/profile") == 0) {
        if (req.method == HttpMethod::HTTP_M_GET) {
            if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED,
                                  false, ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
                handleGetSystemProfile(req, resp);
            }
            return;
        }
        if (req.method == HttpMethod::HTTP_M_PUT) {
            if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR,
                                  true, ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
                handlePutSystemProfile(req, resp);
            }
            return;
        }
        ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET or PUT", reqId);
        return;
    }

    ApiResponseHelper::writeError(resp, 404U, "ENDPOINT_NOT_FOUND",
                                  "Requested /api/v1 route does not exist", reqId);
#endif  // !ENABLE_WEB_READONLY_MONITOR
}

// ============================================================================
// Compact Strictly Read-Only Public Monitoring Endpoint (GET /api/v1/public/status)
// ============================================================================
void ApiRouter::handleGetPublicStatus(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("deviceName",
                deps_.identity != nullptr ? deps_.identity->getInfo().deviceName : FW_PRODUCT_NAME);
    w.keyString("deviceId", deps_.identity != nullptr ? deps_.identity->getDeviceId() : "TV-UNKNOWN");
    const uint32_t uptimeSec = deps_.clock != nullptr ? (deps_.clock->millis() / 1000UL) : 0UL;
    w.keyUInt("uptimeSec", uptimeSec);

    bool installationVerified = false;
    bool primarySensorHealthy = false;
    bool isFloatOnly          = true;

    w.key("water");
    w.beginObject();
    if (deps_.sensorManager != nullptr) {
        const sensors::SensorSystemConfiguration& sc = deps_.sensorManager->getConfig();
        const sensors::SensorMeasurement& m          = deps_.sensorManager->getActiveMeasurement();
        installationVerified                         = sc.installationVerified;
        primarySensorHealthy =
            m.measurementValid && (m.health == sensors::SensorHealthState::HEALTHY);
        isFloatOnly = (sc.primaryType == sensors::SensorType::FLOAT_SWITCH ||
                       m.sensorType == sensors::SensorType::FLOAT_SWITCH);

        const hal::TimeMs nowMs = deps_.clock != nullptr ? deps_.clock->millis() : 0UL;
        const uint32_t ageMs    = (nowMs >= m.timestampMs) ? (nowMs - m.timestampMs) : 0UL;
        const bool isStale      = (ageMs > app_config::SENSOR_DEFAULT_STALE_MS);
        const bool validLive    = m.measurementValid && !isStale;

        const char* sourceCls = "UNAVAILABLE";
        if (!m.measurementValid) {
            sourceCls = "UNAVAILABLE";
        } else if (isStale) {
            sourceCls = "STALE";
        } else if (m.source == sensors::MeasurementSource::ESTIMATED) {
            sourceCls = "ESTIMATED";
        } else if (sc.primaryType == sensors::SensorType::RESISTIVE_REED ||
                   m.category == sensors::MeasurementCategory::DISCRETE) {
            sourceCls = "DISCRETE";
        } else {
            sourceCls = "MEASURED";
        }

        const char* sensorSimple = "UNAVAILABLE";
        if (m.calibrationStatus == sensors::CalibrationStatus::UNCALIBRATED && !isFloatOnly) {
            sensorSimple = "CALIBRATION_NEEDED";
        } else if (validLive && m.health == sensors::SensorHealthState::HEALTHY) {
            sensorSimple = "GOOD";
        } else if (m.measurementValid) {
            sensorSimple = "CHECK_SENSOR";
        }

        w.keyString("sensorType", ApiResponseHelper::sensorTypeToApiStr(sc.primaryType));
        w.keyString("sensorStatus", sensorSimple);
        w.keyBool("measurementValid", validLive);
        w.keyString("source", sourceCls);
        w.keyUInt("ageMs", ageMs);

        if (sc.tankConfig.capacityLiters > 0.0f) {
            w.keyFloat("capacityLiters", sc.tankConfig.capacityLiters, 1U);
        } else {
            w.keyNull("capacityLiters");
        }

        // Strict sensor honesty: NEVER fabricate percentage or volume from a binary float switch!
        if (isFloatOnly) {
            w.keyNull("levelPct");
            w.keyNull("volumeLiters");
            const char* fState = "UNAVAILABLE";
            if (validLive && m.thresholdReached.hasValue() && installationVerified) {
                const sensors::FloatSwitchConfig& fc = sc.floatConfig;
                const bool active                    = m.thresholdReached.value;
                if (fc.controlMode == sensors::FloatControlMode::CABLE_HYSTERESIS) {
                    const bool fillDemand = fc.activeMeansFillDemand ? active : !active;
                    fState = fillDemand
                                 ? (fc.role == sensors::FloatSwitchRole::LOW_LEVEL ? "LOW"
                                                                                   : "BELOW_FULL")
                                 : "FULL";
                } else if (fc.controlMode == sensors::FloatControlMode::FIXED_LOW_LEVEL ||
                           fc.role == sensors::FloatSwitchRole::LOW_LEVEL) {
                    const bool isLow = fc.detectsAtOrAbove ? !active : active;
                    fState           = isLow ? "LOW" : "BELOW_FULL";
                } else {
                    const bool isFull = fc.detectsAtOrAbove ? active : !active;
                    fState            = isFull ? "FULL" : "BELOW_FULL";
                }
            }
            w.keyString("floatState", fState);
        } else {
            w.keyOptionalFloat("levelPct", validLive && m.waterLevelPct.hasValue(),
                               m.waterLevelPct.valueOr(0.0f), 1U);
            w.keyOptionalFloat("volumeLiters", validLive && m.waterVolumeLiters.hasValue(),
                               m.waterVolumeLiters.valueOr(0.0f), 1U);
            w.keyNull("floatState");
        }

        // Advisory predictive interpolation (explicitly separated from direct measurement)
        bool hasEst = false;
        float estPct = 0.0f;
        if (deps_.predictionEngine != nullptr) {
            const prediction::PredictionTelemetrySnapshot& pt =
                deps_.predictionEngine->getTelemetry();
            if (pt.estimatedLevelAvailable &&
                pt.levelSource == prediction::EstimationSource::ESTIMATED_WATER_BALANCE) {
                hasEst = true;
                estPct = pt.estimatedLevelPct;
            }
        }
        w.keyOptionalFloat("estimatedLevelPct", hasEst, estPct, 1U);
    } else {
        w.keyString("sensorType", "FLOAT_SWITCH");
        w.keyString("sensorStatus", "UNAVAILABLE");
        w.keyBool("measurementValid", false);
        w.keyString("source", "UNAVAILABLE");
        w.keyUInt("ageMs", 0UL);
        w.keyNull("capacityLiters");
        w.keyNull("levelPct");
        w.keyNull("volumeLiters");
        w.keyString("floatState", "UNAVAILABLE");
        w.keyNull("estimatedLevelPct");
    }
    w.endObject();

    bool pumpLockedOut        = false;
    bool safetyShutdownActive = false;
    if (deps_.safetyManager != nullptr) {
        const safety::SafetyTelemetrySnapshot sf = deps_.safetyManager->getTelemetrySnapshot();
        pumpLockedOut                            = sf.lockoutActive;
        safetyShutdownActive =
            (sf.safetyState == safety::SafetyState::LOCKOUT ||
             sf.safetyState == safety::SafetyState::SHUTDOWN_REQUIRED);
    }

    w.key("pump");
    w.beginObject();
    bool pumpRunning = false;
    if (deps_.pumpController != nullptr) {
        const pump::PumpTelemetrySnapshot pt = deps_.pumpController->getTelemetrySnapshot();
        pumpRunning                          = pt.commandedRelayOn;
        const char* simpleState              = "OFF";
        if (pumpLockedOut || safetyShutdownActive) {
            simpleState = "STOPPED_PROTECTION";
        } else if (pt.commandedRelayOn) {
            simpleState = "RUNNING";
        } else if (pt.cooldownRemainingSec > 0UL) {
            simpleState = "COOLDOWN";
        }
        const char* simpleMode = "OFF";
        if (pt.operatingMode == pump::PumpMode::AUTOMATIC) {
            simpleMode = "AUTOMATIC";
        } else if (pt.operatingMode == pump::PumpMode::MANUAL) {
            simpleMode = "MANUAL";
        }
        w.keyString("state", simpleState);
        w.keyString("mode", simpleMode);
        w.keyBool("running", pumpRunning);

        const bool timeSynced =
            (deps_.timeService != nullptr && deps_.timeService->hasValidWallClock());
        if (timeSynced && deps_.storageManager != nullptr) {
            stats::HistoricalAggregateSummary daySum{};
            if (deps_.storageManager->computeAggregate(
                    stats::AggregationWindowMode::CALENDAR_DAILY, daySum) ==
                storage::StorageResult::SUCCESS) {
                w.keyUInt("todayDurationSec",
                          static_cast<uint32_t>(daySum.totalPumpingDurationSec) +
                              pt.currentRuntimeSec);
                w.keyBool("todayDurationReliable", true);
            } else {
                w.keyNull("todayDurationSec");
                w.keyBool("todayDurationReliable", false);
            }
        } else if (uptimeSec <= 86400UL) {
            w.keyUInt("todayDurationSec", pt.totalCommandedRuntimeSec);
            w.keyBool("todayDurationReliable", true);
        } else {
            w.keyNull("todayDurationSec");
            w.keyBool("todayDurationReliable", false);
        }
    } else {
        w.keyString("state", "OFF");
        w.keyString("mode", "OFF");
        w.keyBool("running", false);
        w.keyNull("todayDurationSec");
        w.keyBool("todayDurationReliable", false);
    }
    w.endObject();

    w.key("estimate");
    w.beginObject();
    if (deps_.predictionEngine != nullptr) {
        const prediction::PredictionTelemetrySnapshot& pt = deps_.predictionEngine->getTelemetry();
        if (pumpRunning && pt.timeToFullAvailable) {
            w.keyBool("available", true);
            w.keyString("targetLabel", "Full");
            w.keyFloat("timeToTargetSec", pt.timeToFullSec, 0U);
            w.keyString("source", "ESTIMATED");
        } else if (!pumpRunning && pt.timeToRefillAvailable) {
            w.keyBool("available", true);
            w.keyString("targetLabel", "Next refill");
            w.keyFloat("timeToTargetSec", pt.timeToRefillSec, 0U);
            w.keyString("source", "ESTIMATED");
        } else {
            w.keyBool("available", false);
            w.keyNull("targetLabel");
            w.keyNull("timeToTargetSec");
            w.keyString("source", "UNAVAILABLE");
        }
    } else {
        w.keyBool("available", false);
        w.keyNull("targetLabel");
        w.keyNull("timeToTargetSec");
        w.keyString("source", "UNAVAILABLE");
    }
    w.endObject();

    const fault::FaultManager* fm =
        (deps_.safetyManager != nullptr) ? &deps_.safetyManager->getFaultManager() : nullptr;
    const fault::DomesticHealthSummary hSum = fault::DomesticFaultTranslator::summarize(
        fm, pumpLockedOut, safetyShutdownActive, installationVerified, primarySensorHealthy);
    w.key("health");
    w.beginObject();
    w.keyString("category", hSum.categoryCode);
    w.keyString("label", hSum.categoryLabel);
    w.key("warnings");
    w.beginArray();
    for (size_t i = 0U; i < hSum.warningCount; ++i) {
        w.beginObject();
        w.keyString("title", hSum.warnings[i].title);
        w.keyString("message", hSum.warnings[i].message);
        w.keyString("action", hSum.warnings[i].action);
        w.keyBool("isProtectionStop", hSum.warnings[i].isProtectionStop);
        w.endObject();
    }
    w.endArray();
    w.endObject();

    w.keyBool("bleAvailable", ENABLE_BLE != 0);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

#if !ENABLE_WEB_READONLY_MONITOR
// ============================================================================
// Device Routes (Section 9 — Minimal Public Non-Sensitive Info)
// ============================================================================

void ApiRouter::handleGetDevice(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("deviceId", deps_.identity != nullptr ? deps_.identity->getDeviceId() : "TV-UNKNOWN");
    w.keyString("productModel",
                deps_.identity != nullptr ? deps_.identity->getInfo().productModel : FW_PRODUCT_NAME);
    w.keyString("serialNumber",
                deps_.identity != nullptr ? deps_.identity->getSerialNumber() : "UNPROVISIONED");
    w.keyString("deviceName",
                deps_.identity != nullptr ? deps_.identity->getInfo().deviceName : FW_PRODUCT_NAME);
    w.keyString("firmwareVersion", FW_VERSION_STRING);
    w.keyString("buildId", FW_BUILD_ID);
    w.keyString("gitCommit", FW_GIT_COMMIT);
    w.keyString("releaseChannel", FW_RELEASE_CHANNEL);
    w.keyUInt("securityVersion", FW_SECURITY_VERSION);
    w.keyUInt("configSchemaVersion", FW_CONFIG_SCHEMA_VERSION);
    w.keyUInt("storageSchemaVersion", FW_STORAGE_SCHEMA_VERSION);
    w.keyUInt("bleProtocolVersion", FW_BLE_PROTOCOL_VERSION);
    w.keyString("hardwareRevision",
                deps_.identity != nullptr ? deps_.identity->getInfo().hardwareRevision : FW_HW_REV_COMPAT);
    w.keyString("apiVersion", API_VERSION_STR);
    w.keyUInt("uptimeSec", deps_.clock != nullptr ? (deps_.clock->millis() / 1000UL) : 0UL);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetCapabilities(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("apiVersion", API_VERSION_STR);
    w.key("supportedSensors");
    w.beginArray();
    w.valueString("FLOAT_SWITCH");
    w.valueString("RESISTIVE_REED");
    w.valueString("PRESSURE_HX710");
    w.valueString("NONE");
    w.endArray();
    w.keyString("factoryDefaultSensor", "FLOAT_SWITCH");
    w.key("supportedOperatingModes");
    w.beginArray();
    w.valueString("AUTOMATIC");
    w.valueString("MANUAL");
    w.valueString("OFF");
#if !TANKVIEW_PROD_BUILD
    w.valueString("SERVICE");
#endif
    w.endArray();
    w.key("communicationInterfaces");
    w.beginArray();
    w.valueString("WIFI_STA");
    w.valueString("WIFI_AP");
    w.valueString("REST_V1");
    w.valueString("WEBSOCKET_V1");
    w.valueString("MDNS");
    w.endArray();
    w.key("features");
    w.beginObject();
    w.keyBool("offlineAutonomy", true);
    w.keyBool("authenticationRequiredForControl", true);
    w.keyBool("physicalPumpActivationPermitted", false);
    w.keyBool("physicalPredictivePumpingEnabled", false);
    w.keyBool("bleImplemented", ENABLE_BLE != 0);
    w.keyBool("otaImplemented", ENABLE_OTA != 0);
    w.keyBool("signedOtaSupported", ENABLE_OTA != 0);
    w.keyBool("cloudImplemented", ENABLE_FIREBASE != 0);
    w.keyBool("secureBootEnabled", false);
    w.keyBool("flashEncryptionEnabled", false);
    w.endObject();
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetStatus(const ApiRequest& req, ApiResponse& resp) {
    // Public status returns strictly non-sensitive operational availability summary
    const timesvc::TimeValidity tv =
        deps_.timeService != nullptr ? deps_.timeService->getValidity()
                                     : timesvc::TimeValidity::UNSYNCHRONIZED;
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("deviceId", deps_.identity != nullptr ? deps_.identity->getDeviceId() : "TV-UNKNOWN");
    w.keyString("apiVersion", API_VERSION_STR);
    w.keyString("firmwareVersion", FW_VERSION_STRING);
    w.keyString("systemStatus", "ONLINE_LOCAL");
    w.keyUInt("uptimeSec", deps_.clock != nullptr ? (deps_.clock->millis() / 1000UL) : 0UL);
    w.keyString("timeValidity", ApiResponseHelper::timeValidityToApiStr(tv));
    w.keyBool("authenticationEnforced", true);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetPublicHome(const ApiRequest& req, ApiResponse& resp) {
    // Phase 18.1 Section 4: Strictly sanitized public domestic summary.
    // Never exposes credentials, network secrets, detailed diagnostics, or private history.
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("branding", "TankView");
    w.keyString("deviceName",
                deps_.identity != nullptr ? deps_.identity->getInfo().deviceName : FW_PRODUCT_NAME);
    w.keyString("deviceId", deps_.identity != nullptr ? deps_.identity->getDeviceId() : "TV-UNKNOWN");
    w.keyString("firmwareVersion", FW_VERSION_STRING);

    bool installationVerified = false;
    bool primarySensorHealthy = false;
    bool isFloatOnly          = true;

    w.key("waterLevel");
    w.beginObject();
    if (deps_.sensorManager != nullptr) {
        const sensors::SensorSystemConfiguration& sc = deps_.sensorManager->getConfig();
        const sensors::SensorMeasurement& m          = deps_.sensorManager->getActiveMeasurement();
        installationVerified                         = sc.installationVerified;
        primarySensorHealthy =
            m.measurementValid && (m.health == sensors::SensorHealthState::HEALTHY);
        isFloatOnly = (m.sensorType == sensors::SensorType::FLOAT_SWITCH ||
                       sc.primaryType == sensors::SensorType::FLOAT_SWITCH);

        const hal::TimeMs nowMs = deps_.clock != nullptr ? deps_.clock->millis() : 0UL;
        const uint32_t ageMs    = (nowMs >= m.timestampMs) ? (nowMs - m.timestampMs) : 0UL;
        const bool isStale      = (ageMs > app_config::SENSOR_DEFAULT_STALE_MS);

        const char* sourceCls = "UNAVAILABLE";
        if (!m.measurementValid) {
            sourceCls = "UNAVAILABLE";
        } else if (isStale) {
            sourceCls = "STALE";
        } else if (m.source == sensors::MeasurementSource::ESTIMATED) {
            sourceCls = "ESTIMATED";
        } else {
            sourceCls = "MEASURED";
        }

        const char* sensorSimple = "UNAVAILABLE";
        if (m.calibrationStatus == sensors::CalibrationStatus::UNCALIBRATED && !isFloatOnly) {
            sensorSimple = "CALIBRATION_NEEDED";
        } else if (m.measurementValid && m.health == sensors::SensorHealthState::HEALTHY &&
                   !isStale) {
            sensorSimple = "GOOD";
        } else if (m.measurementValid) {
            sensorSimple = "CHECK_SENSOR";
        }

        w.keyString("primarySensor", ApiResponseHelper::sensorTypeToApiStr(sc.primaryType));
        w.keyString("sourceClassification", sourceCls);
        w.keyString("sensorStatus", sensorSimple);
        w.keyBool("measurementValid", m.measurementValid && !isStale);

        if (sc.tankConfig.capacityLiters > 0.0f) {
            w.keyFloat("tankCapacityLiters", sc.tankConfig.capacityLiters, 1U);
        } else {
            w.keyNull("tankCapacityLiters");
        }

        // Never invent percentages or liters for binary float switch sensors!
        if (isFloatOnly) {
            w.keyNull("waterLevelPct");
            w.keyNull("waterVolumeLiters");
            if (m.measurementValid && m.thresholdReached.hasValue()) {
                w.keyString("floatSwitchState", m.thresholdReached.value ? "THRESHOLD_REACHED"
                                                                         : "BELOW_THRESHOLD");
            } else {
                w.keyString("floatSwitchState", "UNKNOWN");
            }
        } else {
            w.keyOptionalFloat("waterLevelPct", m.measurementValid && m.waterLevelPct.hasValue(),
                               m.waterLevelPct.valueOr(0.0f), 1U);
            w.keyOptionalFloat("waterVolumeLiters",
                               m.measurementValid && m.waterVolumeLiters.hasValue(),
                               m.waterVolumeLiters.valueOr(0.0f), 1U);
            w.keyNull("floatSwitchState");
        }
    } else {
        w.keyString("primarySensor", "FLOAT_SWITCH");
        w.keyString("sourceClassification", "UNAVAILABLE");
        w.keyString("sensorStatus", "UNAVAILABLE");
        w.keyBool("measurementValid", false);
        w.keyNull("tankCapacityLiters");
        w.keyNull("waterLevelPct");
        w.keyNull("waterVolumeLiters");
        w.keyString("floatSwitchState", "UNKNOWN");
    }
    w.endObject();

    bool pumpLockedOut        = false;
    bool safetyShutdownActive = false;
    if (deps_.safetyManager != nullptr) {
        const safety::SafetyTelemetrySnapshot sf = deps_.safetyManager->getTelemetrySnapshot();
        pumpLockedOut                            = sf.lockoutActive;
        safetyShutdownActive =
            (sf.safetyState == safety::SafetyState::LOCKOUT ||
             sf.safetyState == safety::SafetyState::SHUTDOWN_REQUIRED);
    }

    w.key("pump");
    w.beginObject();
    bool pumpRunning = false;
    if (deps_.pumpController != nullptr) {
        const pump::PumpTelemetrySnapshot pt = deps_.pumpController->getTelemetrySnapshot();
        pumpRunning                          = pt.commandedRelayOn;
        const char* simpleState              = "OFF";
        if (pumpLockedOut || safetyShutdownActive) {
            simpleState = "STOPPED_PROTECTION";
        } else if (pt.commandedRelayOn) {
            simpleState = "RUNNING";
        } else if (pt.cooldownRemainingSec > 0UL) {
            simpleState = "COOLDOWN";
        }
        const char* simpleMode = "OFF";
        if (pt.operatingMode == pump::PumpMode::AUTOMATIC) {
            simpleMode = "AUTOMATIC";
        } else if (pt.operatingMode == pump::PumpMode::MANUAL) {
            simpleMode = "MANUAL";
        }
        w.keyString("state", simpleState);
        w.keyString("operatingMode", simpleMode);
        w.keyBool("running", pumpRunning);
        w.keyUInt("currentSessionSec", pt.currentRuntimeSec);
        w.keyUInt("cooldownRemainingSec", pt.cooldownRemainingSec);

        // Reliable today's pumping duration: report synced daily aggregate when available,
        // or session-boot runtime if uptime <= 24 h (honestly tagged).
        const bool timeSynced =
            (deps_.timeService != nullptr && deps_.timeService->hasValidWallClock());
        const uint32_t uptimeSec = deps_.clock != nullptr ? (deps_.clock->millis() / 1000UL) : 0UL;
        if (timeSynced && deps_.storageManager != nullptr) {
            stats::HistoricalAggregateSummary daySum{};
            if (deps_.storageManager->computeAggregate(
                    stats::AggregationWindowMode::CALENDAR_DAILY, daySum) ==
                storage::StorageResult::SUCCESS) {
                w.keyUInt("todayRuntimeSec",
                          static_cast<uint32_t>(daySum.totalPumpingDurationSec) +
                              pt.currentRuntimeSec);
                w.keyBool("todayRuntimeReliable", true);
            } else {
                w.keyNull("todayRuntimeSec");
                w.keyBool("todayRuntimeReliable", false);
            }
        } else if (uptimeSec <= 86400UL) {
            w.keyUInt("todayRuntimeSec", pt.totalCommandedRuntimeSec);
            w.keyBool("todayRuntimeReliable", true);
        } else {
            w.keyNull("todayRuntimeSec");
            w.keyBool("todayRuntimeReliable", false);
        }
    } else {
        w.keyString("state", "OFF");
        w.keyString("operatingMode", "OFF");
        w.keyBool("running", false);
        w.keyUInt("currentSessionSec", 0UL);
        w.keyUInt("cooldownRemainingSec", 0UL);
        w.keyNull("todayRuntimeSec");
        w.keyBool("todayRuntimeReliable", false);
    }
    w.endObject();

    // Background predictive estimate (strictly advisory, clearly tagged ESTIMATED or UNAVAILABLE)
    w.key("estimate");
    w.beginObject();
    if (deps_.predictionEngine != nullptr) {
        const prediction::PredictionTelemetrySnapshot& pt = deps_.predictionEngine->getTelemetry();
        if (pumpRunning && pt.timeToFullAvailable) {
            w.keyString("source", "ESTIMATED");
            w.keyString("targetLabel", "Full");
            w.keyFloat("timeToTargetSec", pt.timeToFullSec, 0U);
            w.keyFloat("confidencePct", pt.confidenceScorePct, 0U);
        } else if (!pumpRunning && pt.timeToRefillAvailable) {
            w.keyString("source", "ESTIMATED");
            w.keyString("targetLabel", "Next refill");
            w.keyFloat("timeToTargetSec", pt.timeToRefillSec, 0U);
            w.keyFloat("confidencePct", pt.confidenceScorePct, 0U);
        } else {
            w.keyString("source", "UNAVAILABLE");
            w.keyNull("targetLabel");
            w.keyNull("timeToTargetSec");
            w.keyFloat("confidencePct", 0.0f, 0U);
        }
    } else {
        w.keyString("source", "UNAVAILABLE");
        w.keyNull("targetLabel");
        w.keyNull("timeToTargetSec");
        w.keyFloat("confidencePct", 0.0f, 0U);
    }
    w.endObject();

    // Translated domestic health summary (3 simple tiers, plain-English warnings)
    const fault::FaultManager* fm =
        (deps_.safetyManager != nullptr) ? &deps_.safetyManager->getFaultManager() : nullptr;
    const fault::DomesticHealthSummary hSum = fault::DomesticFaultTranslator::summarize(
        fm, pumpLockedOut, safetyShutdownActive, installationVerified, primarySensorHealthy);
    w.key("health");
    w.beginObject();
    w.keyString("category", hSum.categoryCode);
    w.keyString("label", hSum.categoryLabel);
    w.keyString("headline", hSum.headline);
    w.keyString("recommendedAction", hSum.recommendedAction);
    w.keyBool("resetRequired", hSum.resetRequired);
    w.key("warnings");
    w.beginArray();
    for (size_t i = 0U; i < hSum.warningCount; ++i) {
        w.beginObject();
        w.keyString("title", hSum.warnings[i].title);
        w.keyString("message", hSum.warnings[i].message);
        w.keyString("action", hSum.warnings[i].action);
        w.keyBool("isProtectionStop", hSum.warnings[i].isProtectionStop);
        w.endObject();
    }
    w.endArray();
    w.endObject();

    bool factoryDefaultActive = false;
    if (deps_.authManager != nullptr) {
        factoryDefaultActive = deps_.authManager->getTelemetrySnapshot().factoryDefaultActive;
    }
    w.keyBool("setupRecommended", !installationVerified || factoryDefaultActive);
    w.keyBool("factoryDefaultPasswordActive", factoryDefaultActive);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetDisplayConfig(const ApiRequest& req, ApiResponse& resp) {
    uint8_t contrast   = app_config::DISPLAY_DEFAULT_CONTRAST;
    uint16_t timeoutSc = app_config::DISPLAY_DEFAULT_TIMEOUT_SEC;
    if (deps_.displayManager != nullptr) {
        contrast  = deps_.displayManager->getContrast();
        timeoutSc = deps_.displayManager->getSleepTimeoutSec();
    } else if (deps_.storageManager != nullptr) {
        const auto& dc = deps_.storageManager->getDeviceConfig();
        contrast       = dc.displayContrast;
        timeoutSc      = dc.displaySleepTimeoutSec;
    }
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyUInt("contrast", contrast);
    w.keyUInt("minContrast", app_config::DISPLAY_CONTRAST_MIN);
    w.keyUInt("maxContrast", app_config::DISPLAY_CONTRAST_MAX);
    w.keyUInt("defaultContrast", app_config::DISPLAY_DEFAULT_CONTRAST);
    w.keyUInt("sleepTimeoutSec", timeoutSc);
    w.key("allowedTimeoutsSec");
    w.beginArray();
    w.valueUInt(0U);
    w.valueUInt(30U);
    w.valueUInt(60U);
    w.valueUInt(300U);
    w.endArray();
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handlePutDisplayConfig(const ApiRequest& req, ApiResponse& resp,
                                       const security::AuthContext& /*auth*/) {
    const char* reqId = req.identity.requestId;
    if (!validateJsonBody(req, resp, reqId)) {
        return;
    }
    bool changed      = false;
    uint32_t contrast = deps_.displayManager != nullptr ? deps_.displayManager->getContrast()
                                                        : app_config::DISPLAY_DEFAULT_CONTRAST;
    uint32_t timeout  = deps_.displayManager != nullptr ? deps_.displayManager->getSleepTimeoutSec()
                                                        : app_config::DISPLAY_DEFAULT_TIMEOUT_SEC;

    if (JsonParser::hasKey(req.body, req.bodyLen, "contrast")) {
        if (JsonParser::getUInt(req.body, req.bodyLen, "contrast", contrast) !=
                JsonParser::ParseStatus::JSON_OK ||
            contrast < app_config::DISPLAY_CONTRAST_MIN || contrast > app_config::DISPLAY_CONTRAST_MAX) {
            ApiResponseHelper::writeError(resp, 422U, "INVALID_CONTRAST",
                                          "contrast must be between 150 and 235", reqId);
            return;
        }
        changed = true;
    }
    if (JsonParser::hasKey(req.body, req.bodyLen, "sleepTimeoutSec")) {
        if (JsonParser::getUInt(req.body, req.bodyLen, "sleepTimeoutSec", timeout) !=
                JsonParser::ParseStatus::JSON_OK ||
            (timeout != 0UL && timeout != 30UL && timeout != 60UL && timeout != 300UL)) {
            ApiResponseHelper::writeError(resp, 422U, "INVALID_TIMEOUT",
                                          "sleepTimeoutSec must be 0, 30, 60, or 300", reqId);
            return;
        }
        changed = true;
    }
    if (!changed) {
        ApiResponseHelper::writeError(resp, 422U, "MISSING_FIELDS",
                                      "Provide contrast or sleepTimeoutSec", reqId);
        return;
    }

    if (deps_.displayManager != nullptr) {
        (void)deps_.displayManager->setContrast(static_cast<uint8_t>(contrast));
        deps_.displayManager->setSleepTimeoutSec(static_cast<uint16_t>(timeout));
    }
    if (deps_.storageManager != nullptr) {
        storage::DeviceConfigurationRecord dc = deps_.storageManager->getDeviceConfig();
        dc.displayContrast                    = static_cast<uint8_t>(contrast);
        dc.displaySleepTimeoutSec             = static_cast<uint16_t>(timeout);
        (void)deps_.storageManager->saveDeviceConfig(dc);
    }

    handleGetDisplayConfig(req, resp);
}

// ============================================================================
// Sensor Routes (Section 10)
// ============================================================================

void ApiRouter::handleGetSensors(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("factoryDefault", "FLOAT_SWITCH");
    w.key("supported");
    w.beginArray();
    w.valueString("FLOAT_SWITCH");
    w.valueString("RESISTIVE_REED");
    w.valueString("PRESSURE_HX710");
    w.valueString("NONE");
    w.endArray();
    if (deps_.sensorManager != nullptr) {
        const sensors::SensorSystemConfiguration& sc = deps_.sensorManager->getConfig();
        w.keyString("primarySensor", ApiResponseHelper::sensorTypeToApiStr(sc.primaryType));
        w.keyString("secondarySensor", ApiResponseHelper::sensorTypeToApiStr(sc.secondaryType));
        w.keyString("activeMeasurementSource",
                    ApiResponseHelper::sensorTypeToApiStr(deps_.sensorManager->getActiveSourceType()));
    }
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetSensorsStatus(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    if (deps_.sensorManager != nullptr) {
        const sensors::SensorSystemConfiguration& sc = deps_.sensorManager->getConfig();
        const sensors::SensorMeasurement& m          = deps_.sensorManager->getActiveMeasurement();
        const bool isFloatOnly = (m.sensorType == sensors::SensorType::FLOAT_SWITCH);

        w.keyString("primarySensor", ApiResponseHelper::sensorTypeToApiStr(sc.primaryType));
        w.keyString("secondarySensor", ApiResponseHelper::sensorTypeToApiStr(sc.secondaryType));
        w.keyString("activeMeasurementSource",
                    ApiResponseHelper::sensorTypeToApiStr(m.sensorType));
        w.keyString("sensorHealth", ApiResponseHelper::sensorHealthToApiStr(m.health));
        w.keyBool("measurementValid", m.measurementValid);
        w.keyString("calibrationStatus",
                    ApiResponseHelper::calibrationStatusToApiStr(m.calibrationStatus));
        w.keyString("sourceClassification",
                    ApiResponseHelper::measurementSourceToApiStr(m.source));

        // Never fabricate continuous percentage or volume for float-only installations!
        if (isFloatOnly) {
            w.keyNull("waterDepthMeters");
            w.keyNull("waterDepthPct");
            w.keyNull("waterLevelPct");
            w.keyNull("waterVolumeLiters");
            w.keyNull("waterVolumePct");
            w.keyNull("minPossibleLevelPct");
            w.keyNull("maxPossibleLevelPct");
            w.keyNull("uncertaintyPct");
            w.keyNull("discreteStepId");
            if (m.thresholdReached.hasValue()) {
                w.keyString("floatSwitchState", m.thresholdReached.value ? "THRESHOLD_REACHED"
                                                                         : "BELOW_THRESHOLD");
            } else {
                w.keyString("floatSwitchState", "UNKNOWN");
            }
        } else {
            const tank::TankModel& tm = deps_.sensorManager->getTankModel();
            const OptionalFloat depthPct =
                m.waterDepthMeters.hasValue() ? tm.computeDepthPercent(m.waterDepthMeters.value)
                                              : OptionalFloat::none();
            const OptionalFloat volPct =
                m.waterDepthMeters.hasValue() ? tm.computeVolumePercent(m.waterDepthMeters.value)
                                              : OptionalFloat::none();
            w.keyOptionalFloat("waterDepthMeters", m.waterDepthMeters.hasValue(),
                               m.waterDepthMeters.valueOr(0.0f), 3U);
            w.keyOptionalFloat("waterDepthPct", depthPct.hasValue(), depthPct.valueOr(0.0f), 2U);
            w.keyOptionalFloat("waterLevelPct", m.waterLevelPct.hasValue(),
                               m.waterLevelPct.valueOr(0.0f), 2U);
            w.keyOptionalFloat("waterVolumeLiters", m.waterVolumeLiters.hasValue(),
                               m.waterVolumeLiters.valueOr(0.0f), 1U);
            w.keyOptionalFloat("waterVolumePct", volPct.hasValue(), volPct.valueOr(0.0f), 2U);
            w.keyOptionalFloat("minPossibleLevelPct", m.minPossibleLevelPct.hasValue(),
                               m.minPossibleLevelPct.valueOr(0.0f), 2U);
            w.keyOptionalFloat("maxPossibleLevelPct", m.maxPossibleLevelPct.hasValue(),
                               m.maxPossibleLevelPct.valueOr(0.0f), 2U);
            w.keyOptionalFloat("uncertaintyPct", m.uncertaintyPct.hasValue(),
                               m.uncertaintyPct.valueOr(0.0f), 2U);
            if (m.discreteStepId.hasValue()) {
                w.keyUInt("discreteStepId", static_cast<uint32_t>(m.discreteStepId.value));
            } else {
                w.keyNull("discreteStepId");
            }
            w.keyNull("floatSwitchState");
        }
        w.keyUInt("reedStepCount", static_cast<uint32_t>(sc.reedConfig.calibration.stepCount));
        w.keyString("floatControlMode", floatControlModeToApiStr(sc.floatConfig.controlMode));
        w.keyString("floatRole", floatRoleToApiStr(sc.floatConfig.role));
        w.keyBool("installationVerified", sc.installationVerified);
        const hal::TimeMs nowMs = deps_.clock != nullptr ? deps_.clock->millis() : 0UL;
        const uint32_t ageMs    = (nowMs >= m.timestampMs) ? (nowMs - m.timestampMs) : 0UL;
        w.keyUInt("measurementAgeMs", ageMs);
    }
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetSensorsSelection(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    if (deps_.configService != nullptr) {
        w.keyString("primarySensor",
                    ApiResponseHelper::sensorTypeToApiStr(deps_.configService->getPrimarySensor()));
        w.keyString("secondarySensor", ApiResponseHelper::sensorTypeToApiStr(
                                           deps_.configService->getSecondarySensor()));
    } else if (deps_.sensorManager != nullptr) {
        w.keyString("primarySensor", ApiResponseHelper::sensorTypeToApiStr(
                                         deps_.sensorManager->getConfig().primaryType));
        w.keyString("secondarySensor", ApiResponseHelper::sensorTypeToApiStr(
                                           deps_.sensorManager->getConfig().secondaryType));
    }
    w.keyString("factoryDefault", "FLOAT_SWITCH");
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handlePutSensorsSelection(const ApiRequest& req, ApiResponse& resp,
                                          const security::AuthContext& auth) {
    const char* reqId = req.identity.requestId;
    if (!validateJsonBody(req, resp, reqId)) {
        return;
    }
    uint32_t expectedRev = 0U;
    if (!checkConfigRevision(req.body, req.bodyLen, resp, reqId, expectedRev)) {
        return;
    }

    char priStr[32] = {0};
    char secStr[32] = {0};
    const bool hasPri =
        JsonParser::getString(req.body, req.bodyLen, "primarySensor", priStr, sizeof(priStr)) ==
        JsonParser::ParseStatus::JSON_OK;
    const bool hasSec =
        JsonParser::getString(req.body, req.bodyLen, "secondarySensor", secStr, sizeof(secStr)) ==
        JsonParser::ParseStatus::JSON_OK;
    if (!hasPri && !hasSec) {
        ApiResponseHelper::writeError(resp, 422U, "MISSING_FIELDS",
                                      "primarySensor or secondarySensor required", reqId);
        return;
    }

    sensors::SensorType priType = sensors::SensorType::NONE;
    sensors::SensorType secType = sensors::SensorType::NONE;
    if (hasPri && !ApiResponseHelper::parseSensorType(priStr, priType)) {
        ApiResponseHelper::writeError(resp, 422U, "UNSUPPORTED_SENSOR_TYPE",
                                      "Unsupported primarySensor type", reqId, priStr);
        return;
    }
    if (hasSec && !ApiResponseHelper::parseSensorType(secStr, secType)) {
        ApiResponseHelper::writeError(resp, 422U, "UNSUPPORTED_SENSOR_TYPE",
                                      "Unsupported secondarySensor type", reqId, secStr);
        return;
    }
    if (hasPri && hasSec && priType != sensors::SensorType::NONE && priType == secType) {
        ApiResponseHelper::writeError(resp, 422U, "DUPLICATE_SENSOR",
                                      "primarySensor and secondarySensor must differ", reqId);
        return;
    }

    if (deps_.commandGateway == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "COMMAND_GATEWAY_UNAVAILABLE",
                                      "CommandGateway unavailable", reqId);
        return;
    }

    commands::GatewayCommand cmd{};
    cmd.type                   = commands::GatewayCommandType::GCMD_SENSOR_SET_SELECTION;
    cmd.source                 = commands::GatewayCommandSource::GSRC_REST_API;
    cmd.expectedConfigRevision = expectedRev;
    cmd.auth                   = auth;
    cmd.hasPrimarySensor       = hasPri;
    cmd.primarySensor          = priType;
    cmd.hasSecondarySensor     = hasSec;
    cmd.secondarySensor        = secType;
    JsonParser::getString(req.body, req.bodyLen, "commandKey", cmd.clientDedupKey,
                          sizeof(cmd.clientDedupKey));

    const commands::CommandSubmitOutcome out = deps_.commandGateway->submit(cmd);
    if (!out.accepted) {
        ApiResponseHelper::writeError(resp, out.httpStatus, out.errorCode, out.message, reqId);
        return;
    }

    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("commandId", out.commandId);
    w.keyString("status", commands::gatewayCommandStateToStr(out.state));
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 202U, reqId, getCurrentConfigRevision());
}

// ============================================================================
// Pump & Command Routes (Sections 11-13)
// ============================================================================

void ApiRouter::handleGetPumpStatus(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    if (deps_.pumpController != nullptr) {
        const pump::PumpTelemetrySnapshot pt = deps_.pumpController->getTelemetrySnapshot();
        w.keyString("pumpState", ApiResponseHelper::pumpStateToApiStr(pt.pumpState));
        w.keyString("commandedRelayState", pt.commandedRelayOn ? "ON" : "OFF");
        w.keyString("verifiedPhysicalPumpState",
                    pt.physicalFeedbackAvailable
                        ? (pt.physicalPumpVerifiedRunning ? "RUNNING" : "OFF")
                        : "UNKNOWN");
        w.keyString("operatingMode", ApiResponseHelper::pumpModeToApiStr(pt.operatingMode));
        w.keyUInt("currentSessionDurationSec", pt.currentRuntimeSec);
        w.keyUInt("remainingPermittedRuntimeSec", pt.remainingPermittedRuntimeSec);
        w.keyUInt("cooldownRemainingSec", pt.cooldownRemainingSec);
        w.keyBool("startAuthorized",
                  deps_.safetyManager != nullptr
                      ? deps_.safetyManager->getTelemetrySnapshot().startAuthorized
                      : false);
        w.keyBool("physicalActivationPermitted", false);
        w.keyString("lastSafetyRejection",
                    ApiResponseHelper::safetyRejectionToApiStr(pt.lastSafetyRejection));
        if (deps_.predictionEngine != nullptr &&
            deps_.predictionEngine->getTelemetry().timeToFullAvailable) {
            w.keyFloat("estimatedRemainingFillSec",
                       deps_.predictionEngine->getTelemetry().timeToFullSec, 1U);
        } else {
            w.keyNull("estimatedRemainingFillSec");
        }
    }
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetPumpConfig(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    if (deps_.pumpController != nullptr) {
        const pump::PumpConfiguration& pc = deps_.pumpController->getConfig();
        w.keyString("defaultMode", ApiResponseHelper::pumpModeToApiStr(pc.defaultMode));
        w.keyFloat("autoStartThresholdPct", pc.autoStartThresholdPct, 1U);
        w.keyFloat("autoStopThresholdPct", pc.autoStopThresholdPct, 1U);
        w.keyUInt("maxContinuousRuntimeSec", pc.maxContinuousRuntimeSec);
        w.keyUInt("maxManualRuntimeSec", pc.maxManualRuntimeSec);
        w.keyUInt("minRestartIntervalSec", pc.minRestartIntervalSec);
        w.keyUInt("dailyMaxRuntimeSec", pc.dailyMaxRuntimeSec);
        w.keyUInt("maxStartsPerHour", pc.maxStartsPerHour);
        w.keyBool("manualControlEnabled", pc.manualControlEnabled);
        w.keyBool("predictiveModeEnabled", false);
    }
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handlePostPumpStart(const ApiRequest& req, ApiResponse& resp,
                                    const security::AuthContext& auth) {
    const char* reqId = req.identity.requestId;
    if (!validateJsonBody(req, resp, reqId)) {
        return;
    }
    if (isCalibrationSessionActive()) {
        ApiResponseHelper::writeError(resp, 409U, "CALIBRATION_IN_PROGRESS",
                                      "Pump activation inhibited while calibration is active",
                                      reqId);
        return;
    }
    uint32_t expectedRev = 0U;
    if (!checkConfigRevision(req.body, req.bodyLen, resp, reqId, expectedRev)) {
        return;
    }

    uint32_t durationSec = 0U;
    if (JsonParser::getUInt(req.body, req.bodyLen, "durationSec", durationSec) !=
        JsonParser::ParseStatus::JSON_OK) {
        ApiResponseHelper::writeError(resp, 422U, "MISSING_BOUNDED_DURATION",
                                      "Explicit bounded durationSec is required for manual start",
                                      reqId);
        return;
    }
    const uint32_t maxManual = deps_.pumpController != nullptr
                                   ? deps_.pumpController->getConfig().maxManualRuntimeSec
                                   : app_config::PUMP_DEFAULT_MAX_MANUAL_SEC;
    if (durationSec == 0U || durationSec > maxManual) {
        ApiResponseHelper::writeError(resp, 422U, "DURATION_OUT_OF_RANGE",
                                      "durationSec exceeds permitted manual runtime bound", reqId);
        return;
    }

    uint32_t expiresInMs = 0U;
    hal::TimeMs expiresAtMs = 0UL;
    if (JsonParser::hasKey(req.body, req.bodyLen, "expiresInMs")) {
        if (JsonParser::getUInt(req.body, req.bodyLen, "expiresInMs", expiresInMs) !=
            JsonParser::ParseStatus::JSON_OK) {
            ApiResponseHelper::writeError(resp, 422U, "INVALID_EXPIRY", "Invalid expiresInMs",
                                          reqId);
            return;
        }
        const hal::TimeMs nowMs = deps_.clock != nullptr ? deps_.clock->millis() : 0UL;
        expiresAtMs             = nowMs + expiresInMs;
    }

    if (deps_.commandGateway == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "COMMAND_GATEWAY_UNAVAILABLE",
                                      "CommandGateway unavailable", reqId);
        return;
    }

    commands::GatewayCommand cmd{};
    cmd.type                   = commands::GatewayCommandType::GCMD_PUMP_START_MANUAL;
    cmd.source                 = commands::GatewayCommandSource::GSRC_REST_API;
    cmd.expectedConfigRevision = expectedRev;
    cmd.expiresAtMs            = expiresAtMs;
    cmd.durationSec            = durationSec;
    cmd.auth                   = auth;
    strncpy(cmd.reason, "rest_manual_start", sizeof(cmd.reason) - 1U);
    JsonParser::getString(req.body, req.bodyLen, "commandKey", cmd.clientDedupKey,
                          sizeof(cmd.clientDedupKey));

    const commands::CommandSubmitOutcome out = deps_.commandGateway->submit(cmd);
    if (!out.accepted) {
        ApiResponseHelper::writeError(resp, out.httpStatus, out.errorCode, out.message, reqId);
        return;
    }

    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("commandId", out.commandId);
    w.keyString("status", commands::gatewayCommandStateToStr(out.state));
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 202U, reqId, getCurrentConfigRevision());
}

void ApiRouter::handlePostPumpStop(const ApiRequest& req, ApiResponse& resp,
                                   const security::AuthContext& auth) {
    const char* reqId = req.identity.requestId;
    bool emergency    = false;
    if (req.bodyLen > 0U) {
        if (!validateJsonBody(req, resp, reqId)) {
            return;
        }
        JsonParser::getBool(req.body, req.bodyLen, "emergency", emergency);
    }
    if (deps_.commandGateway == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "COMMAND_GATEWAY_UNAVAILABLE",
                                      "CommandGateway unavailable", reqId);
        return;
    }

    commands::GatewayCommand cmd{};
    cmd.type   = emergency ? commands::GatewayCommandType::GCMD_PUMP_EMERGENCY_STOP
                           : commands::GatewayCommandType::GCMD_PUMP_STOP;
    cmd.source = commands::GatewayCommandSource::GSRC_REST_API;
    cmd.auth   = auth;
    strncpy(cmd.reason, emergency ? "rest_emergency_stop" : "rest_stop", sizeof(cmd.reason) - 1U);

    const commands::CommandSubmitOutcome out = deps_.commandGateway->submit(cmd);
    if (!out.accepted) {
        ApiResponseHelper::writeError(resp, out.httpStatus, out.errorCode, out.message, reqId);
        return;
    }

    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("commandId", out.commandId);
    w.keyString("status", commands::gatewayCommandStateToStr(out.state));
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 202U, reqId, getCurrentConfigRevision());
}

void ApiRouter::handlePutPumpMode(const ApiRequest& req, ApiResponse& resp,
                                  const security::AuthContext& auth) {
    const char* reqId = req.identity.requestId;
    if (!validateJsonBody(req, resp, reqId)) {
        return;
    }
    uint32_t expectedRev = 0U;
    if (!checkConfigRevision(req.body, req.bodyLen, resp, reqId, expectedRev)) {
        return;
    }
    char modeStr[24] = {0};
    if (JsonParser::getString(req.body, req.bodyLen, "mode", modeStr, sizeof(modeStr)) !=
        JsonParser::ParseStatus::JSON_OK) {
        ApiResponseHelper::writeError(resp, 422U, "MISSING_MODE", "mode field required", reqId);
        return;
    }
    pump::PumpMode targetMode = pump::PumpMode::OFF;
    if (!ApiResponseHelper::parsePumpMode(modeStr, targetMode)) {
        ApiResponseHelper::writeError(resp, 422U, "INVALID_PUMP_MODE", "Unsupported operating mode",
                                      reqId, modeStr);
        return;
    }
    if (targetMode == pump::PumpMode::PREDICTIVE) {
        ApiResponseHelper::writeError(resp, 422U, "PREDICTIVE_MODE_DISABLED",
                                      "Physical predictive pumping remains disabled", reqId,
                                      "DEC-SEC-04");
        return;
    }
#if TANKVIEW_PROD_BUILD
    if (targetMode != pump::PumpMode::AUTOMATIC && targetMode != pump::PumpMode::MANUAL &&
        targetMode != pump::PumpMode::OFF) {
        ApiResponseHelper::writeError(resp, 422U, "MODE_NOT_SUPPORTED",
                                      "Only AUTOMATIC, MANUAL, and OFF modes are available", reqId);
        return;
    }
#endif
    if (deps_.commandGateway == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "COMMAND_GATEWAY_UNAVAILABLE",
                                      "CommandGateway unavailable", reqId);
        return;
    }

    commands::GatewayCommand cmd{};
    cmd.type                   = commands::GatewayCommandType::GCMD_PUMP_SET_MODE;
    cmd.source                 = commands::GatewayCommandSource::GSRC_REST_API;
    cmd.expectedConfigRevision = expectedRev;
    cmd.targetMode             = targetMode;
    cmd.auth                   = auth;
    const commands::CommandSubmitOutcome out = deps_.commandGateway->submit(cmd);
    if (!out.accepted) {
        ApiResponseHelper::writeError(resp, out.httpStatus, out.errorCode, out.message, reqId);
        return;
    }

    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("commandId", out.commandId);
    w.keyString("status", commands::gatewayCommandStateToStr(out.state));
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 202U, reqId, getCurrentConfigRevision());
}

void ApiRouter::handlePatchPumpConfig(const ApiRequest& req, ApiResponse& resp,
                                      const security::AuthContext& auth) {
    handlePatchConfig(req, resp, auth);
}

void ApiRouter::handleGetCommandById(const ApiRequest& req, ApiResponse& resp, const char* cmdId) {
    const char* reqId = req.identity.requestId;
    if (deps_.commandGateway == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "COMMAND_GATEWAY_UNAVAILABLE",
                                      "CommandGateway unavailable", reqId);
        return;
    }
    commands::CommandResultRecord rec{};
    if (!deps_.commandGateway->findResultById(cmdId, rec)) {
        ApiResponseHelper::writeError(resp, 404U, "COMMAND_NOT_FOUND",
                                      "Command identifier not found or evicted", reqId);
        return;
    }
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("commandId", rec.commandId);
    w.keyString("commandType", commands::gatewayCommandTypeToStr(rec.type));
    w.keyString("status", commands::gatewayCommandStateToStr(rec.state));
    w.keyUInt("createdAtMs", rec.createdAtMs);
    w.keyUInt("updatedAtMs", rec.updatedAtMs);
    if (rec.rejectionReason[0] != '\0') {
        w.keyString("rejectionReason", rec.rejectionReason);
    } else {
        w.keyNull("rejectionReason");
    }
    if (rec.detail[0] != '\0') {
        w.keyString("detail", rec.detail);
    } else {
        w.keyNull("detail");
    }
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, reqId,
                                  rec.configRevision > 0U ? rec.configRevision
                                                          : getCurrentConfigRevision());
}

// ============================================================================
// Configuration & Calibration Routes (Sections 14-15)
// ============================================================================

void ApiRouter::handleGetConfig(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyUInt("configurationRevision", getCurrentConfigRevision());
    if (deps_.sensorManager != nullptr) {
        const sensors::SensorSystemConfiguration& sc = deps_.sensorManager->getConfig();
        w.key("sensors");
        w.beginObject();
        w.keyString("primarySensor", ApiResponseHelper::sensorTypeToApiStr(sc.primaryType));
        w.keyString("secondarySensor", ApiResponseHelper::sensorTypeToApiStr(sc.secondaryType));
        w.keyString("factoryDefault", "FLOAT_SWITCH");
        w.endObject();
        w.key("tank");
        w.beginObject();
        w.keyString("geometry", tankGeometryToApiStr(sc.tankConfig.geometry));
        w.keyFloat("heightMeters", sc.tankConfig.heightMeters, 3U);
        w.keyFloat("capacityLiters", sc.tankConfig.capacityLiters, 1U);
        w.endObject();
    }
    if (deps_.pumpController != nullptr) {
        const pump::PumpConfiguration& pc = deps_.pumpController->getConfig();
        w.key("pump");
        w.beginObject();
        w.keyFloat("autoStartThresholdPct", pc.autoStartThresholdPct, 1U);
        w.keyFloat("autoStopThresholdPct", pc.autoStopThresholdPct, 1U);
        w.keyUInt("maxContinuousRuntimeSec", pc.maxContinuousRuntimeSec);
        w.keyUInt("minRestartIntervalSec", pc.minRestartIntervalSec);
        w.keyUInt("maxStartsPerHour", pc.maxStartsPerHour);
        w.endObject();
    }
    if (deps_.wifiManager != nullptr) {
        // Strictly sanitized network preferences — ZERO Wi-Fi passwords or AP secrets!
        const network::NetworkConfiguration& nc = deps_.wifiManager->getConfig();
        w.key("network");
        w.beginObject();
        w.keyString("operatingMode", network::wifiModeToStr(nc.operatingMode));
        w.keyString("hostname", nc.hostname);
        w.keyBool("mdnsActive", deps_.wifiManager->getTelemetrySnapshot().mdnsActive);
        w.keyBool("ntpEnabled", nc.ntpEnabled);
        w.keyInt("timezoneOffsetMinutes", nc.timezoneOffsetMinutes);
        w.endObject();
    }
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handlePatchConfig(const ApiRequest& req, ApiResponse& resp,
                                  const security::AuthContext& auth) {
    const char* reqId = req.identity.requestId;
    if (!validateJsonBody(req, resp, reqId)) {
        return;
    }
    // Reject attempts to weaken mandatory safety restrictions
    if (JsonParser::hasKey(req.body, req.bodyLen, "disableSafety") ||
        JsonParser::hasKey(req.body, req.bodyLen, "bypassSafety") ||
        JsonParser::hasKey(req.body, req.bodyLen, "enablePhysicalPredictive")) {
        ApiResponseHelper::writeError(resp, 422U, "SAFETY_POLICY_VIOLATION",
                                      "Configuration changes cannot weaken mandatory safety rules",
                                      reqId);
        return;
    }

    uint32_t expectedRev = 0U;
    if (!checkConfigRevision(req.body, req.bodyLen, resp, reqId, expectedRev)) {
        return;
    }

    commands::GatewayCommand cmd{};
    cmd.type                   = commands::GatewayCommandType::GCMD_CONFIG_PATCH;
    cmd.source                 = commands::GatewayCommandSource::GSRC_REST_API;
    cmd.expectedConfigRevision = expectedRev;
    cmd.auth                   = auth;

    if (JsonParser::hasKey(req.body, req.bodyLen, "maxContinuousRuntimeSec")) {
        uint32_t maxRun = 0U;
        if (JsonParser::getUInt(req.body, req.bodyLen, "maxContinuousRuntimeSec", maxRun) !=
                JsonParser::ParseStatus::JSON_OK ||
            maxRun < 30U || maxRun > app_config::PUMP_HARD_MAX_RUNTIME_SEC) {
            ApiResponseHelper::writeError(resp, 422U, "INVALID_RUNTIME_LIMIT",
                                          "maxContinuousRuntimeSec must be within 30..7200 s",
                                          reqId);
            return;
        }
        cmd.hasMaxRuntime = true;
        cmd.maxRuntimeSec = maxRun;
    }
    if (JsonParser::hasKey(req.body, req.bodyLen, "minRestartIntervalSec")) {
        uint32_t minRest = 0U;
        if (JsonParser::getUInt(req.body, req.bodyLen, "minRestartIntervalSec", minRest) !=
                JsonParser::ParseStatus::JSON_OK ||
            minRest < 10U || minRest > 3600U) {
            ApiResponseHelper::writeError(resp, 422U, "INVALID_RESTART_DELAY",
                                          "minRestartIntervalSec must be within 10..3600 s", reqId);
            return;
        }
        cmd.hasMinRestart      = true;
        cmd.minRestartDelaySec = minRest;
    }
    if (JsonParser::hasKey(req.body, req.bodyLen, "autoStartThresholdPct") ||
        JsonParser::hasKey(req.body, req.bodyLen, "autoStopThresholdPct")) {
        float startPct = 0.0f;
        float stopPct  = 0.0f;
        if (JsonParser::getFloat(req.body, req.bodyLen, "autoStartThresholdPct", startPct) !=
                JsonParser::ParseStatus::JSON_OK ||
            JsonParser::getFloat(req.body, req.bodyLen, "autoStopThresholdPct", stopPct) !=
                JsonParser::ParseStatus::JSON_OK ||
            startPct < 5.0f || stopPct > 98.0f || (stopPct - startPct) < 5.0f) {
            ApiResponseHelper::writeError(resp, 422U, "INVALID_THRESHOLDS",
                                          "Thresholds must satisfy 5 <= start <= stop-5 <= 98",
                                          reqId);
            return;
        }
        cmd.hasThresholds     = true;
        cmd.startThresholdPct = startPct;
        cmd.stopThresholdPct  = stopPct;
    }

    if (!cmd.hasMaxRuntime && !cmd.hasMinRestart && !cmd.hasThresholds) {
        ApiResponseHelper::writeError(resp, 422U, "NO_SUPPORTED_FIELDS",
                                      "No valid mutable configuration fields supplied", reqId);
        return;
    }

    if (deps_.commandGateway == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "COMMAND_GATEWAY_UNAVAILABLE",
                                      "CommandGateway unavailable", reqId);
        return;
    }
    const commands::CommandSubmitOutcome out = deps_.commandGateway->submit(cmd);
    if (!out.accepted) {
        ApiResponseHelper::writeError(resp, out.httpStatus, out.errorCode, out.message, reqId);
        return;
    }

    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("commandId", out.commandId);
    w.keyString("status", commands::gatewayCommandStateToStr(out.state));
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 202U, reqId, getCurrentConfigRevision());
}

void ApiRouter::handleGetConfigBackup(const ApiRequest& req, ApiResponse& resp) {
    // Phase 13 DEC-P13-03: Export-only sanitized configuration backup (ADMIN only).
    // Strictly excludes Wi-Fi passwords, password hashes, session tokens, recovery secrets,
    // and TLS private keys. Signed transactional import is deferred to Phase 17.
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("backupSchemaVersion", "1.0.0");
    w.keyBool("sanitized", true);
    w.keyBool("importSupported", false);
    w.keyUInt("configurationRevision", getCurrentConfigRevision());
    w.key("excludedSecretCategories");
    w.beginArray();
    w.valueString("wifi_passwords");
    w.valueString("user_password_hashes");
    w.valueString("session_tokens");
    w.valueString("recovery_secrets");
    w.valueString("tls_private_keys");
    w.endArray();
    w.key("device");
    w.beginObject();
    w.keyString("deviceId", deps_.identity != nullptr ? deps_.identity->getDeviceId() : "TV-UNKNOWN");
    w.keyString("firmwareVersion", FW_VERSION_STRING);
    w.endObject();
    if (deps_.sensorManager != nullptr) {
        const sensors::SensorSystemConfiguration& sc = deps_.sensorManager->getConfig();
        const tank::TankModel& tm                    = deps_.sensorManager->getTankModel();
        w.key("sensors");
        w.beginObject();
        w.keyString("primarySensor", ApiResponseHelper::sensorTypeToApiStr(sc.primaryType));
        w.keyString("secondarySensor", ApiResponseHelper::sensorTypeToApiStr(sc.secondaryType));
        w.endObject();
        w.key("tank");
        w.beginObject();
        w.keyString("geometry", tankGeometryToApiStr(sc.tankConfig.geometry));
        w.keyBool("configured", tm.isConfigured());
        w.keyFloat("capacityLiters", sc.tankConfig.capacityLiters, 1U);
        w.keyFloat("heightMeters", sc.tankConfig.heightMeters, 3U);
        w.endObject();
    }
    if (deps_.pumpController != nullptr) {
        const pump::PumpConfiguration& pc = deps_.pumpController->getConfig();
        w.key("pump");
        w.beginObject();
        w.keyString("mode", ApiResponseHelper::pumpModeToApiStr(deps_.pumpController->getMode()));
        w.keyUInt("maxContinuousRuntimeSec", pc.maxContinuousRuntimeSec);
        w.keyUInt("minRestartIntervalSec", pc.minRestartIntervalSec);
        w.keyUInt("maxStartsPerHour", pc.maxStartsPerHour);
        w.keyFloat("autoStartThresholdPct", pc.autoStartThresholdPct, 1U);
        w.keyFloat("autoStopThresholdPct", pc.autoStopThresholdPct, 1U);
        w.endObject();
    }
    w.key("energy");
    w.beginObject();
    w.keyBool("enabled",
              energyConfig_.ratedInputPowerKw > 0.0f ||
                  (energyConfig_.ratedHorsepower > 0.0f && energyConfig_.motorEfficiency > 0.0f));
    w.keyOptionalFloat("ratedInputPowerKw", energyConfig_.ratedInputPowerKw > 0.0f,
                       energyConfig_.ratedInputPowerKw, 3U);
    w.keyOptionalFloat("ratedHorsepower", energyConfig_.ratedHorsepower > 0.0f,
                       energyConfig_.ratedHorsepower, 3U);
    w.keyOptionalFloat("motorEfficiency", energyConfig_.motorEfficiency > 0.0f,
                       energyConfig_.motorEfficiency, 3U);
    w.keyOptionalFloat("electricityTariff", energyConfig_.electricityTariff > 0.0f,
                       energyConfig_.electricityTariff, 2U);
    w.keyString("currencyCode", energyConfig_.currencyCode);
    w.endObject();
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetEnergyConfig(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyBool("enabled",
              energyConfig_.ratedInputPowerKw > 0.0f ||
                  (energyConfig_.ratedHorsepower > 0.0f && energyConfig_.motorEfficiency > 0.0f));
    w.keyBool("electricalSensingAvailable", false);
    w.keyOptionalFloat("ratedInputPowerKw", energyConfig_.ratedInputPowerKw > 0.0f,
                       energyConfig_.ratedInputPowerKw, 3U);
    w.keyOptionalFloat("ratedHorsepower", energyConfig_.ratedHorsepower > 0.0f,
                       energyConfig_.ratedHorsepower, 3U);
    w.keyOptionalFloat("motorEfficiency", energyConfig_.motorEfficiency > 0.0f,
                       energyConfig_.motorEfficiency, 3U);
    w.keyOptionalFloat("electricityTariff", energyConfig_.electricityTariff > 0.0f,
                       energyConfig_.electricityTariff, 2U);
    w.keyString("currencyCode", energyConfig_.currencyCode);
    w.keyString("tariffSourceNote", "user_configured_no_hardcoded_default");
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handlePatchEnergyConfig(const ApiRequest& req, ApiResponse& resp) {
#if !ENABLE_HISTORICAL_ANALYTICS
    ApiResponseHelper::writeError(resp, 501U, "FEATURE_DISABLED_IN_PROFILE",
                                  "Energy analytics disabled in this production profile",
                                  req.identity.requestId);
    return;
#else
    const char* reqId = req.identity.requestId;
    if (!validateJsonBody(req, resp, reqId)) {
        return;
    }
    uint32_t expectedRev = 0U;
    if (!checkConfigRevision(req.body, req.bodyLen, resp, reqId, expectedRev)) {
        return;
    }
    stats::EnergyEstimationConfig next = energyConfig_;
    if (JsonParser::hasKey(req.body, req.bodyLen, "ratedInputPowerKw")) {
        float kw = 0.0f;
        if (JsonParser::getFloat(req.body, req.bodyLen, "ratedInputPowerKw", kw) ==
            JsonParser::ParseStatus::JSON_OK) {
            next.ratedInputPowerKw = kw;
        } else {
            next.ratedInputPowerKw = 0.0f;
        }
    }
    if (JsonParser::hasKey(req.body, req.bodyLen, "ratedHorsepower")) {
        float hp = 0.0f;
        if (JsonParser::getFloat(req.body, req.bodyLen, "ratedHorsepower", hp) ==
            JsonParser::ParseStatus::JSON_OK) {
            next.ratedHorsepower = hp;
        } else {
            next.ratedHorsepower = 0.0f;
        }
    }
    if (JsonParser::hasKey(req.body, req.bodyLen, "motorEfficiency")) {
        float eff = 0.0f;
        if (JsonParser::getFloat(req.body, req.bodyLen, "motorEfficiency", eff) ==
            JsonParser::ParseStatus::JSON_OK) {
            next.motorEfficiency = eff;
        } else {
            next.motorEfficiency = 0.0f;
        }
    }
    if (JsonParser::hasKey(req.body, req.bodyLen, "electricityTariff")) {
        float tariff = 0.0f;
        if (JsonParser::getFloat(req.body, req.bodyLen, "electricityTariff", tariff) ==
            JsonParser::ParseStatus::JSON_OK) {
            next.electricityTariff = tariff;
        } else {
            next.electricityTariff = 0.0f;
        }
    }
    if (JsonParser::hasKey(req.body, req.bodyLen, "currencyCode")) {
        char curr[8] = {0};
        if (JsonParser::getString(req.body, req.bodyLen, "currencyCode", curr, sizeof(curr)) !=
            JsonParser::ParseStatus::JSON_OK) {
            ApiResponseHelper::writeError(resp, 422U, "INVALID_CURRENCY_CODE",
                                          "currencyCode must be a 3-letter ISO code (e.g., NGN)",
                                          reqId);
            return;
        }
        memset(next.currencyCode, 0, sizeof(next.currencyCode));
        strncpy(next.currencyCode, curr, sizeof(next.currencyCode) - 1U);
    }

    const char* reason = nullptr;
    if (!stats::EnergyEstimator::validateConfig(next, reason)) {
        ApiResponseHelper::writeError(resp, 422U, "INVALID_ENERGY_CONFIG",
                                      reason != nullptr ? reason : "Invalid energy configuration",
                                      reqId);
        return;
    }
    energyConfig_ = next;
    handleGetEnergyConfig(req, resp);
#endif  // ENABLE_HISTORICAL_ANALYTICS
}

void ApiRouter::handleGetCalibrationPreview(const ApiRequest& req, ApiResponse& resp) {
    const char* reqId = req.identity.requestId;
    const bool active = isCalibrationSessionActive();
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyBool("sessionActive", active);
    w.keyUInt("sessionId", active ? calSessionSeq_ : 0UL);
    w.keyString("sensorType",
                active ? ApiResponseHelper::sensorTypeToApiStr(calSession_.sensorType) : "NONE");
    w.keyUInt("samplesCollected", active ? calSession_.sampleCount : 0UL);
    w.keyBool("previousCalibrationPreserved", true);
    w.keyBool("autoRestartsPump", false);

    bool valid = false;
    const char* note = "No active calibration session";
    if (active) {
        if (calSession_.sensorType == sensors::SensorType::FLOAT_SWITCH) {
            valid = true;
            note  = "Float switch wiring & role verification ready to commit";
        } else if (calSession_.sampleCount < 2U) {
            valid = false;
            note  = "At least 2 distinct ascending reference points are required";
        } else {
            bool monotonicRef = true;
            bool distinctRaw  = true;
            for (uint8_t i = 1U; i < calSession_.sampleCount; ++i) {
                if (calSession_.samplesRef[i] <= calSession_.samplesRef[i - 1U]) {
                    monotonicRef = false;
                }
                if (fabsf(calSession_.samplesRaw[i] - calSession_.samplesRaw[i - 1U]) < 1.0f) {
                    distinctRaw = false;
                }
            }
            valid = monotonicRef && distinctRaw;
            note  = valid ? "Calibration curve validated by firmware; ready to commit"
                          : "Reference values must be strictly ascending with distinct raw readings";
        }
    }
    w.keyBool("previewValid", valid);
    w.keyString("validationMessage", note);
    w.key("points");
    w.beginArray();
    if (active) {
        for (uint8_t i = 0U; i < calSession_.sampleCount; ++i) {
            w.beginObject();
            w.keyUInt("index", static_cast<uint32_t>(i));
            w.keyFloat("rawValue", calSession_.samplesRaw[i], 2U);
            w.keyFloat("referenceValue", calSession_.samplesRef[i], 3U);
            w.endObject();
        }
    }
    w.endArray();
    if (active && valid && calSession_.sampleCount >= 2U) {
        const float rawSpan =
            calSession_.samplesRaw[calSession_.sampleCount - 1U] - calSession_.samplesRaw[0];
        const float refSpan =
            calSession_.samplesRef[calSession_.sampleCount - 1U] - calSession_.samplesRef[0];
        w.keyFloat("rawSpan", rawSpan, 2U);
        w.keyFloat("referenceSpan", refSpan, 3U);
        w.keyOptionalFloat("countsPerUnit", fabsf(refSpan) > 1e-4f, rawSpan / refSpan, 2U);
    } else {
        w.keyNull("rawSpan");
        w.keyNull("referenceSpan");
        w.keyNull("countsPerUnit");
    }
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
}

void ApiRouter::handleGetCalibrationAll(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyBool("sessionActive", isCalibrationSessionActive());
    if (isCalibrationSessionActive()) {
        w.keyString("sessionSensor", ApiResponseHelper::sensorTypeToApiStr(calSession_.sensorType));
        w.keyUInt("samplesCollected", calSession_.sampleCount);
    }
    w.key("sensors");
    w.beginArray();
    w.valueString("FLOAT_SWITCH");
    w.valueString("RESISTIVE_REED");
    w.valueString("PRESSURE_HX710");
    w.endArray();
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetCalibrationSensor(const ApiRequest& req, ApiResponse& resp,
                                           const char* sensor) {
    const char* reqId = req.identity.requestId;
    sensors::SensorType st = sensors::SensorType::NONE;
    if (!ApiResponseHelper::parseSensorType(sensor, st) || st == sensors::SensorType::NONE) {
        ApiResponseHelper::writeError(resp, 404U, "SENSOR_NOT_FOUND",
                                      "Unsupported calibration sensor", reqId, sensor);
        return;
    }
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("sensorType", ApiResponseHelper::sensorTypeToApiStr(st));
    if (deps_.storageManager != nullptr) {
        auto& cal = deps_.storageManager->getCalibrationStore();
        if (st == sensors::SensorType::PRESSURE_HX710) {
            calibration::PressureCalibrationRecord pr =
                calibration::PressureCalibrationRecord::createDefault();
            const bool loaded = (cal.loadPressure(pr) == storage::StorageResult::SUCCESS);
            w.keyBool("persisted", loaded);
            w.keyUInt("calibrationRevision", pr.calibrationRevision);
            w.keyBool("calibrated", pr.data.calibrated);
        } else if (st == sensors::SensorType::RESISTIVE_REED) {
            calibration::ReedCalibrationRecord rr =
                calibration::ReedCalibrationRecord::createDefault();
            const bool loaded = (cal.loadReed(rr) == storage::StorageResult::SUCCESS);
            w.keyBool("persisted", loaded);
            w.keyUInt("calibrationRevision", rr.calibrationRevision);
            w.keyUInt("stepCount", static_cast<uint32_t>(rr.table.stepCount));
        } else {
            calibration::FloatCalibrationRecord fr =
                calibration::FloatCalibrationRecord::createDefault();
            const bool loaded = (cal.loadFloat(fr) == storage::StorageResult::SUCCESS);
            w.keyBool("persisted", loaded);
            w.keyUInt("calibrationRevision", fr.calibrationRevision);
            w.keyBool("normallyOpen", fr.normallyOpen);
            w.keyBool("installationVerified", fr.installationVerified);
        }
    }
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
}

void ApiRouter::handlePostCalibrationStart(const ApiRequest& req, ApiResponse& resp) {
    const char* reqId = req.identity.requestId;
    if (!validateJsonBody(req, resp, reqId)) {
        return;
    }
    if (deps_.pumpController != nullptr &&
        deps_.pumpController->getState() == pump::PumpState::RUNNING) {
        ApiResponseHelper::writeError(resp, 409U, "PUMP_RUNNING",
                                      "Cannot start calibration while pump is running", reqId);
        return;
    }
    char sensorStr[32] = {0};
    sensors::SensorType st = sensors::SensorType::NONE;
    if (JsonParser::getString(req.body, req.bodyLen, "sensorType", sensorStr, sizeof(sensorStr)) !=
            JsonParser::ParseStatus::JSON_OK ||
        !ApiResponseHelper::parseSensorType(sensorStr, st) || st == sensors::SensorType::NONE) {
        ApiResponseHelper::writeError(resp, 422U, "UNSUPPORTED_CALIBRATION_SENSOR",
                                      "Valid sensorType required (PRESSURE_HX710, RESISTIVE_REED, FLOAT_SWITCH)",
                                      reqId);
        return;
    }
    const hal::TimeMs nowMs   = deps_.clock != nullptr ? deps_.clock->millis() : 0UL;
    memset(&calSession_, 0, sizeof(calSession_));
    ++calSessionSeq_;
    calSession_.active      = true;
    calSession_.sensorType  = st;
    calSession_.startedAtMs = nowMs;
    calSession_.expiresAtMs = nowMs + app_config::CALIBRATION_SESSION_TIMEOUT_MS;

    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyBool("sessionActive", true);
    w.keyUInt("sessionId", calSessionSeq_);
    w.keyString("sensorType", ApiResponseHelper::sensorTypeToApiStr(st));
    w.keyUInt("timeoutSec", app_config::CALIBRATION_SESSION_TIMEOUT_MS / 1000UL);
    w.keyBool("autoRestartsPump", false);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
}

void ApiRouter::handlePostCalibrationSample(const ApiRequest& req, ApiResponse& resp) {
    const char* reqId = req.identity.requestId;
    if (!validateJsonBody(req, resp, reqId)) {
        return;
    }
    if (!isCalibrationSessionActive()) {
        calSession_.active = false;
        ApiResponseHelper::writeError(resp, 409U, "NO_ACTIVE_CALIBRATION",
                                      "No active calibration session", reqId);
        return;
    }
    if (calSession_.sampleCount >= 4U) {
        ApiResponseHelper::writeError(resp, 422U, "SAMPLE_LIMIT_REACHED",
                                      "Maximum calibration samples already collected", reqId);
        return;
    }
    float rawVal = 0.0f;
    float refVal = 0.0f;
    if (JsonParser::getFloat(req.body, req.bodyLen, "rawValue", rawVal) !=
            JsonParser::ParseStatus::JSON_OK ||
        JsonParser::getFloat(req.body, req.bodyLen, "referenceValue", refVal) !=
            JsonParser::ParseStatus::JSON_OK ||
        refVal < 0.0f) {
        ApiResponseHelper::writeError(resp, 422U, "INVALID_CALIBRATION_SAMPLE",
                                      "Finite rawValue and non-negative referenceValue required",
                                      reqId);
        return;
    }
    // Optional sample stability verification: reject noisy/unstable sensor readings
    if (JsonParser::hasKey(req.body, req.bodyLen, "sampleSpread")) {
        float spread = 0.0f;
        const float maxSpread =
            (calSession_.sensorType == sensors::SensorType::PRESSURE_HX710) ? 5000.0f : 50.0f;
        if (JsonParser::getFloat(req.body, req.bodyLen, "sampleSpread", spread) !=
                JsonParser::ParseStatus::JSON_OK ||
            spread < 0.0f || spread > maxSpread) {
            ApiResponseHelper::writeError(
                resp, 422U, "UNSTABLE_CALIBRATION_SAMPLE",
                "Sensor reading spread exceeds stability threshold; wait for reading to settle",
                reqId, "sample_unstable");
            return;
        }
    }
    calSession_.samplesRaw[calSession_.sampleCount] = rawVal;
    calSession_.samplesRef[calSession_.sampleCount] = refVal;
    ++calSession_.sampleCount;

    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyUInt("sessionId", calSessionSeq_);
    w.keyString("sensorType", ApiResponseHelper::sensorTypeToApiStr(calSession_.sensorType));
    w.keyUInt("samplesCollected", calSession_.sampleCount);
    w.keyBool("sampleAccepted", true);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
}

void ApiRouter::handlePostCalibrationCommit(const ApiRequest& req, ApiResponse& resp) {
    const char* reqId = req.identity.requestId;
    if (!isCalibrationSessionActive()) {
        calSession_.active = false;
        ApiResponseHelper::writeError(resp, 409U, "NO_ACTIVE_CALIBRATION",
                                      "No active calibration session to commit", reqId);
        return;
    }
    // Never commit incomplete or invalid calibration — preserves previous valid calibration!
    if (calSession_.sensorType == sensors::SensorType::PRESSURE_HX710) {
        if (calSession_.sampleCount < 2U ||
            fabsf(calSession_.samplesRaw[1] - calSession_.samplesRaw[0]) < 1.0f ||
            calSession_.samplesRef[1] <= calSession_.samplesRef[0]) {
            ApiResponseHelper::writeError(
                resp, 422U, "INCOMPLETE_CALIBRATION",
                "Pressure calibration requires 2 distinct ascending reference points", reqId);
            return;
        }
        if (deps_.storageManager != nullptr) {
            calibration::PressureCalibrationRecord pr =
                calibration::PressureCalibrationRecord::createDefault();
            deps_.storageManager->getCalibrationStore().loadPressure(pr);
            const hal::TimeMs nowMs = deps_.clock != nullptr ? deps_.clock->millis() : 0UL;
            pr.data = calibration::PressureCalibrationData::createTwoPoint(
                static_cast<int32_t>(calSession_.samplesRaw[0]),
                static_cast<int32_t>(calSession_.samplesRaw[1]), calSession_.samplesRef[1], nowMs);
            ++pr.calibrationRevision;
            if (deps_.storageManager->getCalibrationStore().savePressure(pr) !=
                storage::StorageResult::SUCCESS) {
                ApiResponseHelper::writeError(resp, 500U, "CALIBRATION_SAVE_FAILED",
                                              "Failed to persist calibration", reqId);
                return;
            }
        }
    } else if (calSession_.sensorType == sensors::SensorType::FLOAT_SWITCH) {
        if (deps_.storageManager != nullptr) {
            calibration::FloatCalibrationRecord fr =
                calibration::FloatCalibrationRecord::createDefault();
            deps_.storageManager->getCalibrationStore().loadFloat(fr);
            ++fr.calibrationRevision;
            deps_.storageManager->getCalibrationStore().saveFloat(fr);
        }
    } else {
        // Reed multi-step tables require full ordered calibration table validation
        if (calSession_.sampleCount < 2U) {
            ApiResponseHelper::writeError(resp, 422U, "INCOMPLETE_CALIBRATION",
                                          "At least 2 ordered calibration points required", reqId);
            return;
        }
    }

    const sensors::SensorType committed = calSession_.sensorType;
    memset(&calSession_, 0, sizeof(calSession_));
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyBool("committed", true);
    w.keyString("sensorType", ApiResponseHelper::sensorTypeToApiStr(committed));
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
}

void ApiRouter::handlePostCalibrationCancel(const ApiRequest& req, ApiResponse& resp) {
    memset(&calSession_, 0, sizeof(calSession_));
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyBool("cancelled", true);
    w.keyBool("previousCalibrationPreserved", true);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

// ============================================================================
// Safety & Fault Routes (Sections 16-17)
// ============================================================================

void ApiRouter::handleGetSafetyStatus(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    if (deps_.safetyManager != nullptr) {
        const safety::SafetyTelemetrySnapshot st = deps_.safetyManager->getTelemetrySnapshot();
        w.keyString("safetyState", ApiResponseHelper::safetyStateToApiStr(st.safetyState));
        w.keyBool("startAuthorized", st.startAuthorized);
        w.keyBool("continueRunningAuthorized", st.continueRunningAuthorized);
        w.keyUInt("activeFaultCount", static_cast<uint32_t>(st.activeFaultCount));
        w.keyString("highestFaultSeverity", fault::faultSeverityToStr(st.highestFaultSeverity));
        w.keyBool("lockoutActive", st.lockoutActive);
        w.keyBool("recoveryEligible", st.recoveryEligible);
        w.keyUInt("maxPermittedRuntimeSec", st.maxPermittedRuntimeSec);
        w.keyUInt("restartRestrictionRemainingSec", st.restartRestrictionRemainingSec);
        w.keyString("rejectionReason",
                    ApiResponseHelper::safetyRejectionToApiStr(st.rejectionReason));
        w.keyString("requiredCorrectiveAction",
                    st.highestFaultCorrectiveAction != nullptr ? st.highestFaultCorrectiveAction
                                                               : "NONE");
    }
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetSafetyCapabilities(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    if (deps_.safetyManager != nullptr) {
        const safety::SafetyTelemetrySnapshot st = deps_.safetyManager->getTelemetrySnapshot();
        w.keyBool("independentOverflowHwAvailable", st.independentOverflowHwAvailable);
        w.keyBool("dryRunHwAvailable", st.dryRunHwAvailable);
        w.keyBool("contactorFeedbackAvailable", st.contactorFeedbackAvailable);
        w.keyBool("electricalSensingAvailable", st.electricalSensingAvailable);
        w.keyBool("physicalRelayActivationPermitted", st.physicalRelayActivationPermitted);
        w.keyBool("predictiveActivationPermitted", st.predictiveActivationPermitted);
        w.keyBool("safetyBypassSupported", false);
    }
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetFaults(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.key("active");
    w.beginArray();
    if (deps_.safetyManager != nullptr) {
        const auto& fm = deps_.safetyManager->getFaultManager();
        for (size_t i = 0U; i < fm.getActiveCount(); ++i) {
            const fault::FaultRecord* f = fm.getActiveFault(i);
            if (f == nullptr) {
                continue;
            }
            w.beginObject();
            w.keyUInt("faultId", f->faultId);
            w.keyString("code", fault::getFaultMetadata(f->code).shortName);
            w.keyString("category", fault::faultCategoryToStr(f->category));
            w.keyString("severity", fault::faultSeverityToStr(f->severity));
            w.keyString("confidence", fault::faultConfidenceToStr(f->confidence));
            w.keyBool("active", f->active);
            w.keyBool("acknowledged", f->acknowledged);
            w.keyBool("latched", f->latched);
            w.keyString("correctiveAction",
                        f->recommendedAction != nullptr ? f->recommendedAction : "NONE");
            w.endObject();
        }
    }
    w.endArray();
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetFaultById(const ApiRequest& req, ApiResponse& resp, uint32_t faultId) {
    const char* reqId = req.identity.requestId;
    if (deps_.safetyManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "SAFETY_UNAVAILABLE", "SafetyManager unavailable",
                                      reqId);
        return;
    }
    const fault::FaultRecord* f = deps_.safetyManager->getFaultManager().findActiveById(faultId);
    if (f == nullptr) {
        ApiResponseHelper::writeError(resp, 404U, "FAULT_NOT_FOUND", "Active fault ID not found",
                                      reqId);
        return;
    }
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyUInt("faultId", f->faultId);
    w.keyString("code", fault::getFaultMetadata(f->code).shortName);
    w.keyString("category", fault::faultCategoryToStr(f->category));
    w.keyString("severity", fault::faultSeverityToStr(f->severity));
    w.keyString("confidence", fault::faultConfidenceToStr(f->confidence));
    w.keyBool("active", f->active);
    w.keyBool("acknowledged", f->acknowledged);
    w.keyBool("latched", f->latched);
    w.keyBool("recoveryEligible", f->recoveryEligible);
    w.keyUInt("occurrenceCount", f->occurrenceCount);
    w.keyString("evidenceText", f->evidenceText != nullptr ? f->evidenceText : "");
    w.keyString("correctiveAction",
                f->recommendedAction != nullptr ? f->recommendedAction : "NONE");
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
}

void ApiRouter::handlePostFaultAck(const ApiRequest& req, ApiResponse& resp,
                                   const security::AuthContext& auth) {
    const char* reqId = req.identity.requestId;
    uint32_t faultId  = 0U;
    if (req.bodyLen > 0U) {
        if (!validateJsonBody(req, resp, reqId)) {
            return;
        }
        if (JsonParser::hasKey(req.body, req.bodyLen, "faultId") &&
            JsonParser::getUInt(req.body, req.bodyLen, "faultId", faultId) !=
                JsonParser::ParseStatus::JSON_OK) {
            ApiResponseHelper::writeError(resp, 422U, "INVALID_FAULT_ID",
                                          "faultId must be an unsigned integer", reqId);
            return;
        }
    }
    if (deps_.commandGateway == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "COMMAND_GATEWAY_UNAVAILABLE",
                                      "CommandGateway unavailable", reqId);
        return;
    }

    commands::GatewayCommand cmd{};
    cmd.type    = commands::GatewayCommandType::GCMD_FAULT_ACKNOWLEDGE;
    cmd.source  = commands::GatewayCommandSource::GSRC_REST_API;
    cmd.faultId = faultId;
    cmd.auth    = auth;
    const commands::CommandSubmitOutcome out = deps_.commandGateway->submit(cmd);
    if (!out.accepted) {
        ApiResponseHelper::writeError(resp, out.httpStatus, out.errorCode, out.message, reqId);
        return;
    }

    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("commandId", out.commandId);
    w.keyString("status", commands::gatewayCommandStateToStr(out.state));
    w.keyBool("clearsActiveUnsafeCondition", false);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 202U, reqId, getCurrentConfigRevision());
}

void ApiRouter::handlePostFaultReset(const ApiRequest& req, ApiResponse& resp,
                                     const security::AuthContext& auth) {
    const char* reqId = req.identity.requestId;
    if (!validateJsonBody(req, resp, reqId)) {
        return;
    }
    bool confirmed = false;
    if (JsonParser::getBool(req.body, req.bodyLen, "confirmed", confirmed) !=
            JsonParser::ParseStatus::JSON_OK ||
        !confirmed) {
        ApiResponseHelper::writeError(resp, 422U, "CONFIRMATION_REQUIRED",
                                      "confirmed=true is required for fault reset", reqId);
        return;
    }
    if (deps_.commandGateway == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "COMMAND_GATEWAY_UNAVAILABLE",
                                      "CommandGateway unavailable", reqId);
        return;
    }

    commands::GatewayCommand cmd{};
    cmd.type      = commands::GatewayCommandType::GCMD_FAULT_RESET;
    cmd.source    = commands::GatewayCommandSource::GSRC_REST_API;
    cmd.confirmed = true;
    cmd.auth      = auth;
    const commands::CommandSubmitOutcome out = deps_.commandGateway->submit(cmd);
    if (!out.accepted) {
        ApiResponseHelper::writeError(resp, out.httpStatus, out.errorCode, out.message, reqId);
        return;
    }

    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("commandId", out.commandId);
    w.keyString("status", commands::gatewayCommandStateToStr(out.state));
    w.keyBool("autoStartsPump", false);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 202U, reqId, getCurrentConfigRevision());
}
#endif  // !ENABLE_WEB_READONLY_MONITOR

}  // namespace api
}  // namespace tankview
