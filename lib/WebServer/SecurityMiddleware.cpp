#include "SecurityMiddleware.h"

#include <string.h>

namespace tankview {
namespace security {

AuthContext AuthContext::unauthenticated(const char* ip, const char* reqId) {
    AuthContext c{};
    c.authenticated = false;
    c.role          = AuthRole::ROLE_NONE;
    c.csrfVerified  = false;
    c.isMockAuth    = false;
    if (ip != nullptr) {
        strncpy(c.clientIp, ip, sizeof(c.clientIp) - 1U);
    }
    if (reqId != nullptr) {
        strncpy(c.requestId, reqId, sizeof(c.requestId) - 1U);
    }
    return c;
}

AuthContext DefaultDenyAuthProvider::authenticate(const RequestIdentity& id) const {
    return AuthContext::unauthenticated(id.clientIp, id.requestId);
}

MockTestAuthProvider::MockTestAuthProvider()
    : forced_(false), forcedRole_(AuthRole::ROLE_NONE), forcedCsrf_(false) {
    memset(forcedPrincipal_, 0, sizeof(forcedPrincipal_));
}

void MockTestAuthProvider::setForcedContext(bool enabled, AuthRole role, const char* principal,
                                            bool csrfOk) {
    forced_     = enabled;
    forcedRole_ = role;
    forcedCsrf_ = csrfOk;
    memset(forcedPrincipal_, 0, sizeof(forcedPrincipal_));
    if (principal != nullptr) {
        strncpy(forcedPrincipal_, principal, sizeof(forcedPrincipal_) - 1U);
    }
}

AuthContext MockTestAuthProvider::authenticate(const RequestIdentity& id) const {
    AuthContext ctx = AuthContext::unauthenticated(id.clientIp, id.requestId);
    if (forced_ && forcedRole_ != AuthRole::ROLE_NONE) {
        ctx.authenticated = true;
        ctx.role          = forcedRole_;
        ctx.csrfVerified  = forcedCsrf_;
        ctx.isMockAuth    = true;
        strncpy(ctx.principalId, forcedPrincipal_, sizeof(ctx.principalId) - 1U);
        strncpy(ctx.sessionId, "mock-sess", sizeof(ctx.sessionId) - 1U);
        return ctx;
    }

    // Optional explicit mock token format ONLY in isolated test provider: "MockRole <ROLE>"
    if (strncmp(id.authHeader, "MockRole ", 9U) == 0) {
        const char* r = id.authHeader + 9U;
        AuthRole role = AuthRole::ROLE_NONE;
        if (strcmp(r, "VIEWER") == 0) {
            role = AuthRole::ROLE_VIEWER;
        } else if (strcmp(r, "OPERATOR") == 0) {
            role = AuthRole::ROLE_OPERATOR;
        } else if (strcmp(r, "ADMINISTRATOR") == 0) {
            role = AuthRole::ROLE_ADMINISTRATOR;
        } else if (strcmp(r, "SERVICE") == 0) {
            role = AuthRole::ROLE_SERVICE;
        }
        if (role != AuthRole::ROLE_NONE) {
            ctx.authenticated = true;
            ctx.role          = role;
            ctx.csrfVerified  = (id.csrfToken[0] != '\0');
            ctx.isMockAuth    = true;
            strncpy(ctx.principalId, "mock-client", sizeof(ctx.principalId) - 1U);
            strncpy(ctx.sessionId, "mock-sess", sizeof(ctx.sessionId) - 1U);
        }
    }
    return ctx;
}

SecurityMiddleware::SecurityMiddleware(const IAuthProvider& authProvider, const hal::IClock& clock)
    : authProvider_(authProvider),
      clock_(clock),
      eventHead_(0U),
      eventCount_(0U),
      nextEventId_(1UL),
      deniedCount_(0UL) {
    memset(allowedHost_, 0, sizeof(allowedHost_));
    memset(events_, 0, sizeof(events_));
}

void SecurityMiddleware::setAllowedOriginHost(const char* host) {
    memset(allowedHost_, 0, sizeof(allowedHost_));
    if (host != nullptr) {
        strncpy(allowedHost_, host, sizeof(allowedHost_) - 1U);
    }
}

AuthContext SecurityMiddleware::authenticateRequest(const RequestIdentity& id) const {
    return authProvider_.authenticate(id);
}

bool SecurityMiddleware::roleSatisfiesLevel(AuthRole role, EndpointAccessLevel level) {
    switch (level) {
        case EndpointAccessLevel::ACCESS_PUBLIC:
            return true;
        case EndpointAccessLevel::ACCESS_AUTHENTICATED:
            return (role == AuthRole::ROLE_VIEWER || role == AuthRole::ROLE_OPERATOR ||
                    role == AuthRole::ROLE_ADMINISTRATOR || role == AuthRole::ROLE_SERVICE ||
                    role == AuthRole::ROLE_INTERNAL);
        case EndpointAccessLevel::ACCESS_ADMINISTRATOR:
            return (role == AuthRole::ROLE_ADMINISTRATOR || role == AuthRole::ROLE_SERVICE ||
                    role == AuthRole::ROLE_INTERNAL);
        case EndpointAccessLevel::ACCESS_SERVICE:
            return (role == AuthRole::ROLE_SERVICE || role == AuthRole::ROLE_INTERNAL);
        case EndpointAccessLevel::ACCESS_INTERNAL:
            return (role == AuthRole::ROLE_INTERNAL);
        default:
            return false;
    }
}

bool SecurityMiddleware::isOriginAllowed(const char* originHeader,
                                         EndpointAccessLevel level) const {
    // Missing Origin header (same-origin GET, curl, native clients) is permitted
    if (originHeader == nullptr || originHeader[0] == '\0') {
        return true;
    }
    // Reject obvious wildcards or non-HTTP(S) schemes
    if (strcmp(originHeader, "*") == 0 || strcmp(originHeader, "null") == 0) {
        return false;
    }
    const char* hostStart = nullptr;
    if (strncmp(originHeader, "http://", 7U) == 0) {
        hostStart = originHeader + 7U;
    } else if (strncmp(originHeader, "https://", 8U) == 0) {
        hostStart = originHeader + 8U;
    } else {
        return false;
    }

    // Allow local device host / local IP / .local mDNS origins only
    if (allowedHost_[0] != '\0' && strncmp(hostStart, allowedHost_, strlen(allowedHost_)) == 0) {
        return true;
    }
    if (strncmp(hostStart, "192.168.", 8U) == 0 || strncmp(hostStart, "10.", 3U) == 0 ||
        strncmp(hostStart, "127.0.0.1", 9U) == 0 || strncmp(hostStart, "localhost", 9U) == 0) {
        return true;
    }
    if (strstr(hostStart, ".local") != nullptr) {
        return true;
    }
    (void)level;
    return false;
}

AuthDecision SecurityMiddleware::authorize(const AuthContext& ctx,
                                           EndpointAccessLevel requiredLevel, bool isStateMutation,
                                           const char* path, const char* originHeader) {
    if (!isOriginAllowed(originHeader, requiredLevel)) {
        ++deniedCount_;
        logSecurityEvent(SecurityEventType::SEC_EVT_ORIGIN_REJECTED, ctx.clientIp, path,
                         "origin_not_allowed");
        return {false, AuthDecisionCode::DECISION_ORIGIN_REJECTED, 403U, "origin_rejected"};
    }

    if (requiredLevel == EndpointAccessLevel::ACCESS_PUBLIC) {
        return {true, AuthDecisionCode::DECISION_ALLOWED, 200U, "public"};
    }

    if (requiredLevel == EndpointAccessLevel::ACCESS_INTERNAL &&
        ctx.role != AuthRole::ROLE_INTERNAL) {
        ++deniedCount_;
        logSecurityEvent(SecurityEventType::SEC_EVT_FORBIDDEN_ROLE, ctx.clientIp, path,
                         "internal_only");
        return {false, AuthDecisionCode::DECISION_INTERNAL_ONLY, 403U, "internal_only"};
    }

    if (!ctx.authenticated || ctx.role == AuthRole::ROLE_NONE) {
        ++deniedCount_;
        logSecurityEvent(SecurityEventType::SEC_EVT_AUTH_DENIED, ctx.clientIp, path,
                         "authentication_required");
        return {false, AuthDecisionCode::DECISION_UNAUTHENTICATED, 401U,
                "authentication_required"};
    }

    if (!roleSatisfiesLevel(ctx.role, requiredLevel)) {
        ++deniedCount_;
        logSecurityEvent(SecurityEventType::SEC_EVT_FORBIDDEN_ROLE, ctx.clientIp, path,
                         "insufficient_role");
        return {false, AuthDecisionCode::DECISION_FORBIDDEN_ROLE, 403U, "insufficient_role"};
    }

    // Phase 10 CSRF boundary: state mutations using cookie auth OR browser Origin require CSRF!
    if (isStateMutation &&
        (ctx.cookieAuth || (originHeader != nullptr && originHeader[0] != '\0')) &&
        !ctx.csrfVerified) {
        ++deniedCount_;
        logSecurityEvent(SecurityEventType::SEC_EVT_AUTH_DENIED, ctx.clientIp, path,
                         "csrf_token_required");
        return {false, AuthDecisionCode::DECISION_CSRF_REQUIRED, 403U, "csrf_token_required"};
    }

    return {true, AuthDecisionCode::DECISION_ALLOWED, 200U, "authorized"};
}

void SecurityMiddleware::logSecurityEvent(SecurityEventType type, const char* clientIp,
                                          const char* path, const char* detail) {
    if (eventCount_ >= app_config::SECURITY_EVENT_LOG_CAPACITY) {
        eventHead_ = (eventHead_ + 1U) % app_config::SECURITY_EVENT_LOG_CAPACITY;
        --eventCount_;
    }
    const size_t idx = (eventHead_ + eventCount_) % app_config::SECURITY_EVENT_LOG_CAPACITY;
    SecurityEventRecord& rec = events_[idx];
    memset(&rec, 0, sizeof(rec));
    rec.eventId     = nextEventId_++;
    rec.type        = type;
    rec.timestampMs = clock_.millis();
    if (clientIp != nullptr) {
        strncpy(rec.clientIp, clientIp, sizeof(rec.clientIp) - 1U);
    }
    if (path != nullptr) {
        strncpy(rec.path, path, sizeof(rec.path) - 1U);
    }
    if (detail != nullptr) {
        strncpy(rec.detail, detail, sizeof(rec.detail) - 1U);
    }
    ++eventCount_;
}

const SecurityEventRecord* SecurityMiddleware::getLatestEvent(size_t indexFromNewest) const {
    if (indexFromNewest >= eventCount_) {
        return nullptr;
    }
    const size_t offset = eventCount_ - 1U - indexFromNewest;
    const size_t idx    = (eventHead_ + offset) % app_config::SECURITY_EVENT_LOG_CAPACITY;
    return &events_[idx];
}

}  // namespace security
}  // namespace tankview
