#ifndef TANKVIEW_AUTH_TYPES_H
#define TANKVIEW_AUTH_TYPES_H

#include <stddef.h>
#include <stdint.h>

#include "HalTypes.h"

namespace tankview {
namespace security {

// Endpoint / WebSocket topic access classifications (Phase 9 Section 8)
enum class EndpointAccessLevel : uint8_t {
    ACCESS_PUBLIC = 0,
    ACCESS_AUTHENTICATED,
    ACCESS_ADMINISTRATOR,
    ACCESS_SERVICE,
    ACCESS_INTERNAL
};

enum class AuthRole : uint8_t {
    ROLE_NONE = 0,
    ROLE_VIEWER,
    ROLE_OPERATOR,
    ROLE_ADMINISTRATOR,
    ROLE_SERVICE,
    ROLE_INTERNAL
};

inline const char* authRoleToStr(AuthRole r) {
    switch (r) {
        case AuthRole::ROLE_VIEWER:
            return "VIEWER";
        case AuthRole::ROLE_OPERATOR:
            return "OPERATOR";
        case AuthRole::ROLE_ADMINISTRATOR:
            return "ADMINISTRATOR";
        case AuthRole::ROLE_SERVICE:
            return "SERVICE";
        case AuthRole::ROLE_INTERNAL:
            return "INTERNAL";
        case AuthRole::ROLE_NONE:
        default:
            return "NONE";
    }
}

inline const char* accessLevelToStr(EndpointAccessLevel l) {
    switch (l) {
        case EndpointAccessLevel::ACCESS_PUBLIC:
            return "PUBLIC";
        case EndpointAccessLevel::ACCESS_AUTHENTICATED:
            return "AUTHENTICATED";
        case EndpointAccessLevel::ACCESS_ADMINISTRATOR:
            return "ADMINISTRATOR";
        case EndpointAccessLevel::ACCESS_SERVICE:
            return "SERVICE";
        case EndpointAccessLevel::ACCESS_INTERNAL:
        default:
            return "INTERNAL";
    }
}

struct RequestIdentity {
    char clientIp[40];
    char origin[96];
    char authHeader[128];
    char cookieHeader[128];
    char wsTicket[65];
    char csrfToken[65];
    char requestId[24];
};

struct AuthContext {
    bool     authenticated;
    AuthRole role;
    bool     csrfVerified;
    bool     isMockAuth;
    bool     cookieAuth;
    bool     mustChangePassword;
    uint32_t userId;
    uint32_t credentialRevision;
    char     principalId[32];
    char     sessionId[32];
    char     clientIp[40];
    char     requestId[24];

    static AuthContext unauthenticated(const char* ip = nullptr, const char* reqId = nullptr);
};

enum class AuthDecisionCode : uint8_t {
    DECISION_ALLOWED = 0,
    DECISION_UNAUTHENTICATED,
    DECISION_FORBIDDEN_ROLE,
    DECISION_CSRF_REQUIRED,
    DECISION_ORIGIN_REJECTED,
    DECISION_INTERNAL_ONLY,
    DECISION_TRANSPORT_SECURITY_REQUIRED
};

struct AuthDecision {
    bool             allowed;
    AuthDecisionCode code;
    uint16_t         httpStatus;
    const char*      reason;
};

enum class SecurityEventType : uint8_t {
    SEC_EVT_AUTH_DENIED = 0,
    SEC_EVT_FORBIDDEN_ROLE,
    SEC_EVT_ORIGIN_REJECTED,
    SEC_EVT_RATE_LIMITED,
    SEC_EVT_TRAVERSAL_BLOCKED,
    SEC_EVT_MALFORMED_REQUEST,
    SEC_EVT_WS_AUTH_DENIED
};

struct SecurityEventRecord {
    uint32_t          eventId;
    SecurityEventType type;
    hal::TimeMs       timestampMs;
    char              clientIp[40];
    char              path[64];
    char              detail[48];
};

}  // namespace security
}  // namespace tankview

#endif  // TANKVIEW_AUTH_TYPES_H
