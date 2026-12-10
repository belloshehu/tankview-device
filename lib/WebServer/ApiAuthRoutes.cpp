#include "ApiRouter.h"
#include "feature_config.h"

#if !ENABLE_WEB_READONLY_MONITOR
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ApiResponse.h"
#include "AuthenticationManager.h"
#include "CryptoRng.h"
#include "RateLimiter.h"
#include "SecurityMiddleware.h"
#include "version.h"

namespace tankview {
namespace api {

namespace {

void writeSessionCookie(ApiResponse& resp, const char* rawTokenHex, bool secureFlag, bool clear) {
    if (clear) {
        snprintf(resp.setCookieHeader, sizeof(resp.setCookieHeader),
                 "tv_session=; Max-Age=0; HttpOnly; SameSite=Strict; Path=/%s",
                 secureFlag ? "; Secure" : "");
    } else if (rawTokenHex != nullptr && rawTokenHex[0] != '\0') {
        snprintf(resp.setCookieHeader, sizeof(resp.setCookieHeader),
                 "tv_session=%s; HttpOnly; SameSite=Strict; Path=/%s", rawTokenHex,
                 secureFlag ? "; Secure" : "");
    }
}

void writeAuthError(ApiResponse& resp, const auth::AuthOutcome& o, const char* reqId) {
    resp.retryAfterSec = o.retryAfterSec;
    ApiResponseHelper::writeError(resp, o.httpStatus, auth::authResultCodeToStr(o.code),
                                  (o.detail != nullptr) ? o.detail : "Authentication error", reqId,
                                  o.detail);
}

void writePermissionsArray(JsonWriter& w, auth::UserRole role) {
    w.key("permissions");
    w.beginArray();
    for (uint8_t i = 1U; i < static_cast<uint8_t>(auth::Permission::PERM_COUNT); ++i) {
        const auto p = static_cast<auth::Permission>(i);
        if (auth::AuthorizationManager::hasPermission(role, p)) {
            w.valueString(auth::permissionToStr(p));
        }
    }
    w.endArray();
}

#if ENABLE_MULTI_USER_MANAGEMENT
void writeUserSummary(JsonWriter& w, const auth::UserRecord& u) {
    w.beginObject();
    w.keyUInt("userId", u.userId);
    w.keyString("username", u.username);
    w.keyString("displayName", u.displayName);
    w.keyString("role", auth::userRoleToStr(u.role));
    w.keyString("status", auth::accountStatusToStr(u.status));
    w.keyUInt("credentialRevision", u.credentialRevision);
    w.keyUInt("createdBootId", u.createdBootId);
    w.keyBool("invalidateOnReboot", u.invalidateOnReboot);
    w.endObject();
}

bool parsePositiveUInt(const char* s, uint32_t& outVal) {
    if (s == nullptr || s[0] == '\0') {
        return false;
    }
    char* endPtr          = nullptr;
    const unsigned long v = strtoul(s, &endPtr, 10);
    if (endPtr == s || *endPtr != '\0' || v == 0UL) {
        return false;
    }
    outVal = static_cast<uint32_t>(v);
    return true;
}
#endif

}  // namespace

bool ApiRouter::dispatchAuthAndUserRoutes(const char* sub, const ApiRequest& req,
                                          ApiResponse& resp) {
    const char* reqId = req.identity.requestId;
    security::AuthContext auth{};

    if (strcmp(sub, "/auth/status") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return true;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetAuthStatus(req, resp);
        }
        return true;
    }

    if (strcmp(sub, "/auth/setup/status") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return true;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetAuthSetupStatus(req, resp);
        }
        return true;
    }

    if (strcmp(sub, "/auth/setup") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return true;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, true,
                              ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            handlePostAuthSetup(req, resp);
        }
        return true;
    }

    if (strcmp(sub, "/auth/login") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return true;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, true,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handlePostAuthLogin(req, resp);
        }
        return true;
    }

    if (strcmp(sub, "/auth/logout") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return true;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED, true,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handlePostAuthLogout(req, resp, auth);
        }
        return true;
    }

    if (strcmp(sub, "/auth/session") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return true;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetAuthSession(req, resp, auth);
        }
        return true;
    }

    if (strcmp(sub, "/auth/me") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return true;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetAuthMe(req, resp, auth);
        }
        return true;
    }

    if (strcmp(sub, "/auth/csrf") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return true;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetAuthCsrf(req, resp, auth);
        }
        return true;
    }

    if (strcmp(sub, "/auth/ws-ticket") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return true;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED, true,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handlePostAuthWsTicket(req, resp, auth);
        }
        return true;
    }

    if (strcmp(sub, "/auth/password/change") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return true;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED, true,
                              ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            handlePostAuthPasswordChange(req, resp, auth);
        }
        return true;
    }

    if (strcmp(sub, "/auth/sessions") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return true;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetAuthSessions(req, resp, auth);
        }
        return true;
    }

    if (strncmp(sub, "/auth/sessions/", 15U) == 0 && sub[15] != '\0') {
        if (req.method != HttpMethod::HTTP_M_DELETE) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use DELETE", reqId);
            return true;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED, true,
                              ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            handleDeleteAuthSession(req, resp, auth, sub + 15U);
        }
        return true;
    }

    if (strcmp(sub, "/auth/recovery") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return true;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, true,
                              ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            handlePostAuthRecovery(req, resp);
        }
        return true;
    }

    if (strcmp(sub, "/auth/ownership-transfer") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return true;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_PUBLIC, true,
                              ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            handlePostAuthOwnershipTransfer(req, resp);
        }
        return true;
    }

    // ------------------------------------------------------------------------
    // User Management Endpoints (/api/v1/users*) — PERM_USER_MANAGE
    // Compiled out in domestic single-admin production builds (Phase 18.1)
    // ------------------------------------------------------------------------
    if (strcmp(sub, "/users") == 0 || (strncmp(sub, "/users/", 7U) == 0 && sub[7] != '\0')) {
#if !ENABLE_MULTI_USER_MANAGEMENT
        ApiResponseHelper::writeError(resp, 501U, "FEATURE_DISABLED",
                                      "Multi-user management is disabled in single-admin mode",
                                      reqId);
        return true;
#else
    if (strcmp(sub, "/users") == 0) {
        if (req.method == HttpMethod::HTTP_M_GET) {
            if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR,
                                  false, ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
                handleGetUsers(req, resp);
            }
            return true;
        }
        if (req.method == HttpMethod::HTTP_M_POST) {
            if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR,
                                  true, ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
                handlePostUsers(req, resp, auth);
            }
            return true;
        }
        ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET or POST", reqId);
        return true;
    }

    if (strncmp(sub, "/users/", 7U) == 0 && sub[7] != '\0') {
        const char* rest  = sub + 7U;
        const char* slash = strchr(rest, '/');
        char idBuf[16]    = {0};
        if (slash != nullptr) {
            const size_t n = static_cast<size_t>(slash - rest);
            if (n == 0U || n >= sizeof(idBuf)) {
                ApiResponseHelper::writeError(resp, 400U, "INVALID_USER_ID", "Invalid user id",
                                              reqId);
                return true;
            }
            memcpy(idBuf, rest, n);
            idBuf[n] = '\0';
        } else {
            strncpy(idBuf, rest, sizeof(idBuf) - 1U);
        }

        uint32_t targetId = 0UL;
        if (!parsePositiveUInt(idBuf, targetId)) {
            ApiResponseHelper::writeError(resp, 400U, "INVALID_USER_ID", "Numeric userId required",
                                          reqId);
            return true;
        }

        if (slash == nullptr) {
            if (req.method == HttpMethod::HTTP_M_GET) {
                if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR,
                                      false, ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
                    handleGetUserById(req, resp, targetId);
                }
                return true;
            }
            if (req.method == HttpMethod::HTTP_M_PATCH) {
                if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR,
                                      true, ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
                    handlePatchUserById(req, resp, auth, targetId);
                }
                return true;
            }
            if (req.method == HttpMethod::HTTP_M_DELETE) {
                if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR,
                                      true, ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
                    handleDeleteUserById(req, resp, auth, targetId);
                }
                return true;
            }
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED",
                                          "Use GET, PATCH, or DELETE", reqId);
            return true;
        }

        if (strcmp(slash, "/password/reset") == 0) {
            if (req.method != HttpMethod::HTTP_M_POST) {
                ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
                return true;
            }
            if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR,
                                  true, ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
                handlePostUserPasswordReset(req, resp, auth, targetId);
            }
            return true;
        }

        if (strcmp(slash, "/sessions/revoke") == 0) {
            if (req.method != HttpMethod::HTTP_M_POST) {
                ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
                return true;
            }
            if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR,
                                  true, ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
                handlePostUserSessionsRevoke(req, resp, auth, targetId);
            }
            return true;
        }

        ApiResponseHelper::writeError(resp, 404U, "ENDPOINT_NOT_FOUND", "Unknown user route",
                                      reqId);
        return true;
    }
#endif
    }

    if (strcmp(sub, "/security/audit") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return true;
        }
        if (ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR, false,
                              ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            handleGetSecurityAudit(req, resp);
        }
        return true;
    }

    return false;
}

void ApiRouter::handleGetAuthStatus(const ApiRequest& req, ApiResponse& resp) {
    if (deps_.authManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "AUTH_UNAVAILABLE", "Auth manager unavailable",
                                      req.identity.requestId);
        return;
    }
    const auth::SecurityTelemetrySnapshot st = deps_.authManager->getTelemetrySnapshot();
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyBool("authenticationEnforced", true);
    w.keyBool("singleAdminMode", st.singleAdminMode);
    w.keyBool("factoryDefaultActive", st.factoryDefaultActive);
    w.keyBool("initialSetupCompleted", st.initialSetupCompleted);
    w.keyBool("credentialStoreCorrupted", st.credentialStoreCorrupted);
    w.keyString("transportSecurityMode", auth::transportModeToStr(st.transportMode));
    w.keyBool("authenticatedEndpointsPermitted", st.authenticatedEndpointsPermitted);
    w.keyBool("nvsEncryptionActive", st.nvsEncryptionActive);
    w.keyBool("physicalAuthActive", st.physicalAuthActive);
    w.keyUInt("minPasswordLength", app_config::AUTH_MIN_PASSWORD_LEN);
    w.keyUInt("maxPasswordLength", app_config::AUTH_MAX_PASSWORD_LEN);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetAuthSetupStatus(const ApiRequest& req, ApiResponse& resp) {
    if (deps_.authManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "AUTH_UNAVAILABLE", "Auth manager unavailable",
                                      req.identity.requestId);
        return;
    }
    const auth::SecurityTelemetrySnapshot st = deps_.authManager->getTelemetrySnapshot();
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyBool("setupRequired", !st.initialSetupCompleted && !st.credentialStoreCorrupted);
    w.keyBool("setupCompleted", st.initialSetupCompleted);
    w.keyBool("singleAdminMode", st.singleAdminMode);
    w.keyBool("factoryDefaultActive", st.factoryDefaultActive);
    w.keyBool("recoveryRequired", st.credentialStoreCorrupted);
    w.keyBool("physicalAuthActive", st.physicalAuthActive);
    w.keyUInt("physicalAuthRemainingSec", st.physicalAuthRemainingSec);
    w.keyBool("authenticatedEndpointsPermitted", st.authenticatedEndpointsPermitted);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handlePostAuthSetup(const ApiRequest& req, ApiResponse& resp) {
    if (deps_.authManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "AUTH_UNAVAILABLE", "Auth manager unavailable",
                                      req.identity.requestId);
        return;
    }
    if (!validateJsonBody(req, resp, req.identity.requestId)) {
        return;
    }
    char username[24]     = {0};
    char displayName[32]  = {0};
    char password[68]     = {0};
    char challenge[16]    = {0};
    char authMode[16]     = {0};
    (void)JsonParser::getString(req.body, req.bodyLen, "username", username, sizeof(username));
    (void)JsonParser::getString(req.body, req.bodyLen, "displayName", displayName,
                                sizeof(displayName));
    (void)JsonParser::getString(req.body, req.bodyLen, "password", password, sizeof(password));
    (void)JsonParser::getString(req.body, req.bodyLen, "physicalChallenge", challenge,
                                sizeof(challenge));
    (void)JsonParser::getString(req.body, req.bodyLen, "authMode", authMode, sizeof(authMode));

    const bool useBearer = (strcmp(authMode, "bearer") == 0);
    auth::AuthOutcome o  = deps_.authManager->completeInitialSetup(
        username, displayName, password, challenge, req.identity.clientIp,
        useBearer ? auth::SessionAuthMethod::SESS_BEARER_API
                  : auth::SessionAuthMethod::SESS_COOKIE_BROWSER);
    auth::CryptoRng::secureZero(password, sizeof(password));

    if (!o.ok) {
        writeAuthError(resp, o, req.identity.requestId);
        return;
    }

    if (!useBearer) {
        writeSessionCookie(resp, o.rawTokenHex,
                           deps_.authManager->getTransportSecurity().shouldSetSecureCookieFlag(),
                           false);
    }

    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyUInt("userId", o.userId);
    w.keyString("username", o.username);
    w.keyString("role", auth::userRoleToStr(o.role));
    w.keyString("sessionId", o.sessionId);
    w.keyString("csrfToken", o.csrfTokenHex);
    if (useBearer) {
        w.keyString("accessToken", o.rawTokenHex);
    }
    w.endObject();
    auth::CryptoRng::secureZero(o.rawTokenHex, sizeof(o.rawTokenHex));
    ApiResponseHelper::endSuccess(w, resp, 201U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handlePostAuthLogin(const ApiRequest& req, ApiResponse& resp) {
    if (deps_.authManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "AUTH_UNAVAILABLE", "Auth manager unavailable",
                                      req.identity.requestId);
        return;
    }
    if (!validateJsonBody(req, resp, req.identity.requestId)) {
        return;
    }
    char username[24] = {0};
    char password[68] = {0};
    char authMode[16] = {0};
    (void)JsonParser::getString(req.body, req.bodyLen, "username", username, sizeof(username));
    (void)JsonParser::getString(req.body, req.bodyLen, "password", password, sizeof(password));
    (void)JsonParser::getString(req.body, req.bodyLen, "authMode", authMode, sizeof(authMode));
#if ENABLE_SINGLE_ADMIN_MODE
    if (username[0] == '\0') {
        strncpy(username, "admin", sizeof(username) - 1U);
    }
#endif

    const bool useBearer = (strcmp(authMode, "bearer") == 0);
    auth::AuthOutcome o  = deps_.authManager->authenticateCredentials(
        username, password,
        useBearer ? auth::SessionAuthMethod::SESS_BEARER_API
                  : auth::SessionAuthMethod::SESS_COOKIE_BROWSER,
        req.identity.clientIp);
    auth::CryptoRng::secureZero(password, sizeof(password));

    if (!o.ok) {
        writeAuthError(resp, o, req.identity.requestId);
        return;
    }

    if (!useBearer) {
        writeSessionCookie(resp, o.rawTokenHex,
                           deps_.authManager->getTransportSecurity().shouldSetSecureCookieFlag(),
                           false);
    }

    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyUInt("userId", o.userId);
    w.keyString("username", o.username);
    w.keyString("role", auth::userRoleToStr(o.role));
    w.keyString("sessionId", o.sessionId);
    w.keyString("csrfToken", o.csrfTokenHex);
    w.keyBool("mustChangePassword", o.mustChangePassword);
    w.keyUInt("idleTimeoutSec", app_config::AUTH_SESSION_IDLE_SEC);
    w.keyUInt("absoluteTimeoutSec", app_config::AUTH_SESSION_ABS_SEC);
    if (useBearer) {
        w.keyString("accessToken", o.rawTokenHex);
    }
    writePermissionsArray(w, o.role);
    w.endObject();
    auth::CryptoRng::secureZero(o.rawTokenHex, sizeof(o.rawTokenHex));
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handlePostAuthLogout(const ApiRequest& req, ApiResponse& resp,
                                     const security::AuthContext& auth) {
    if (deps_.authManager != nullptr) {
        (void)deps_.authManager->logoutSession(auth.sessionId, "rest");
        if (auth.cookieAuth) {
            writeSessionCookie(resp, "",
                               deps_.authManager->getTransportSecurity().shouldSetSecureCookieFlag(),
                               true);
        }
    }
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyBool("loggedOut", true);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetAuthSession(const ApiRequest& req, ApiResponse& resp,
                                     const security::AuthContext& auth) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyBool("authenticated", auth.authenticated);
    w.keyUInt("userId", auth.userId);
    w.keyString("username", auth.principalId);
    w.keyString("sessionId", auth.sessionId);
    w.keyString("role", security::authRoleToStr(auth.role));
    w.keyString("authMethod", auth.cookieAuth ? "COOKIE" : "BEARER");
    w.keyBool("mustChangePassword", auth.mustChangePassword);
    w.keyUInt("credentialRevision", auth.credentialRevision);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetAuthMe(const ApiRequest& req, ApiResponse& resp,
                                const security::AuthContext& auth) {
    const auth::UserRole ur = auth::AuthenticationManager::mapSecurityRoleToUserRole(auth.role);
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyUInt("userId", auth.userId);
    w.keyString("username", auth.principalId);
    w.keyString("role", auth::userRoleToStr(ur));
    w.keyBool("mustChangePassword", auth.mustChangePassword);
    if (deps_.authManager != nullptr) {
        const auth::UserRecord* u = deps_.authManager->getUserManager().findById(auth.userId);
        if (u != nullptr) {
            w.keyString("displayName", u->displayName);
            w.keyString("status", auth::accountStatusToStr(u->status));
        } else if (auth.mustChangePassword) {
            w.keyString("displayName", "Administrator");
            w.keyString("status", "FACTORY_TEMP");
        }
    }
    writePermissionsArray(w, ur);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetAuthCsrf(const ApiRequest& req, ApiResponse& resp,
                                  const security::AuthContext& auth) {
    if (deps_.authManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "AUTH_UNAVAILABLE", "Auth manager unavailable",
                                      req.identity.requestId);
        return;
    }
    const auth::SessionValidationResult vr =
        deps_.authManager->revalidateSessionId(auth.sessionId, false);
    if (!vr.valid) {
        ApiResponseHelper::writeError(resp, 401U, "SESSION_EXPIRED", "Active session not found",
                                      req.identity.requestId);
        return;
    }
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("csrfToken", vr.session.csrfToken);
    w.keyString("sessionId", vr.session.sessionId);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handlePostAuthWsTicket(const ApiRequest& req, ApiResponse& resp,
                                       const security::AuthContext& auth) {
    if (deps_.authManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "AUTH_UNAVAILABLE", "Auth manager unavailable",
                                      req.identity.requestId);
        return;
    }
    char ticket[48] = {0};
    if (!deps_.authManager->issueWsTicket(auth.sessionId, ticket, sizeof(ticket))) {
        ApiResponseHelper::writeError(resp, 401U, "SESSION_EXPIRED", "Unable to issue WS ticket",
                                      req.identity.requestId);
        return;
    }
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("wsTicket", ticket);
    w.keyUInt("ttlSec", app_config::AUTH_WS_TICKET_TTL_SEC);
    w.endObject();
    auth::CryptoRng::secureZero(ticket, sizeof(ticket));
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handlePostAuthPasswordChange(const ApiRequest& req, ApiResponse& resp,
                                             const security::AuthContext& auth) {
    if (deps_.authManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "AUTH_UNAVAILABLE", "Auth manager unavailable",
                                      req.identity.requestId);
        return;
    }
    if (!validateJsonBody(req, resp, req.identity.requestId)) {
        return;
    }
    char curPw[68] = {0};
    char newPw[68] = {0};
    (void)JsonParser::getString(req.body, req.bodyLen, "currentPassword", curPw, sizeof(curPw));
    (void)JsonParser::getString(req.body, req.bodyLen, "newPassword", newPw, sizeof(newPw));

    auth::AuthOutcome o = deps_.authManager->changeOwnPassword(
        auth.userId, auth.sessionId, curPw, newPw, req.identity.clientIp,
        auth.cookieAuth ? auth::SessionAuthMethod::SESS_COOKIE_BROWSER
                        : auth::SessionAuthMethod::SESS_BEARER_API);
    auth::CryptoRng::secureZero(curPw, sizeof(curPw));
    auth::CryptoRng::secureZero(newPw, sizeof(newPw));

    if (!o.ok) {
        writeAuthError(resp, o, req.identity.requestId);
        return;
    }

    if (auth.cookieAuth) {
        writeSessionCookie(resp, o.rawTokenHex,
                           deps_.authManager->getTransportSecurity().shouldSetSecureCookieFlag(),
                           false);
    }

    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyBool("passwordChanged", true);
    w.keyBool("mustChangePassword", false);
    w.keyString("sessionId", o.sessionId);
    w.keyString("csrfToken", o.csrfTokenHex);
    if (!auth.cookieAuth) {
        w.keyString("accessToken", o.rawTokenHex);
    }
    w.endObject();
    auth::CryptoRng::secureZero(o.rawTokenHex, sizeof(o.rawTokenHex));
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetAuthSessions(const ApiRequest& req, ApiResponse& resp,
                                      const security::AuthContext& auth) {
    if (deps_.authManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "AUTH_UNAVAILABLE", "Auth manager unavailable",
                                      req.identity.requestId);
        return;
    }
    const bool isAdmin = (auth.role == security::AuthRole::ROLE_ADMINISTRATOR);
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.key("sessions");
    w.beginArray();
    for (size_t i = 0U; i < app_config::AUTH_MAX_SESSIONS; ++i) {
        const auth::SessionRecord* s = deps_.authManager->getSessionManager().getSessionAtSlot(i);
        if (s == nullptr) {
            continue;
        }
        if (!isAdmin && s->userId != auth.userId) {
            continue;
        }
        w.beginObject();
        w.keyString("sessionId", s->sessionId);
        w.keyUInt("userId", s->userId);
        w.keyString("role", auth::userRoleToStr(s->role));
        w.keyString("authMethod",
                    (s->method == auth::SessionAuthMethod::SESS_COOKIE_BROWSER) ? "COOKIE"
                                                                                : "BEARER");
        w.keyString("clientIp", s->clientIp);
        w.keyBool("current", strcmp(s->sessionId, auth.sessionId) == 0);
        w.endObject();
    }
    w.endArray();
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleDeleteAuthSession(const ApiRequest& req, ApiResponse& resp,
                                        const security::AuthContext& auth,
                                        const char* targetSessionId) {
    if (deps_.authManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "AUTH_UNAVAILABLE", "Auth manager unavailable",
                                      req.identity.requestId);
        return;
    }
    const bool isAdmin        = (auth.role == security::AuthRole::ROLE_ADMINISTRATOR);
    const auth::AuthOutcome o = deps_.authManager->revokeSessionById(auth.userId, targetSessionId,
                                                                     isAdmin);
    if (!o.ok) {
        writeAuthError(resp, o, req.identity.requestId);
        return;
    }
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyBool("revoked", true);
    w.keyString("sessionId", targetSessionId);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handlePostAuthRecovery(const ApiRequest& req, ApiResponse& resp) {
    if (deps_.authManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "AUTH_UNAVAILABLE", "Auth manager unavailable",
                                      req.identity.requestId);
        return;
    }
    if (!validateJsonBody(req, resp, req.identity.requestId)) {
        return;
    }
    char challenge[16] = {0};
    char newPw[68]     = {0};
    char fallbackU[24] = "admin";
    (void)JsonParser::getString(req.body, req.bodyLen, "physicalChallenge", challenge,
                                sizeof(challenge));
    (void)JsonParser::getString(req.body, req.bodyLen, "newPassword", newPw, sizeof(newPw));
    (void)JsonParser::getString(req.body, req.bodyLen, "username", fallbackU, sizeof(fallbackU));

    const auth::AuthOutcome o =
        deps_.authManager->completePasswordRecovery(challenge, newPw, fallbackU, "rest");
    auth::CryptoRng::secureZero(newPw, sizeof(newPw));
    if (!o.ok) {
        writeAuthError(resp, o, req.identity.requestId);
        return;
    }
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyBool("recovered", true);
    w.keyUInt("adminUserId", o.userId);
    w.keyBool("allSessionsRevoked", true);
    w.keyBool("operationalDataPreserved", true);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handlePostAuthOwnershipTransfer(const ApiRequest& req, ApiResponse& resp) {
    if (deps_.authManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "AUTH_UNAVAILABLE", "Auth manager unavailable",
                                      req.identity.requestId);
        return;
    }
    if (!validateJsonBody(req, resp, req.identity.requestId)) {
        return;
    }
    char challenge[16]   = {0};
    char username[24]    = {0};
    char displayName[32] = {0};
    char newPw[68]       = {0};
    (void)JsonParser::getString(req.body, req.bodyLen, "physicalChallenge", challenge,
                                sizeof(challenge));
    (void)JsonParser::getString(req.body, req.bodyLen, "username", username, sizeof(username));
    (void)JsonParser::getString(req.body, req.bodyLen, "displayName", displayName,
                                sizeof(displayName));
    (void)JsonParser::getString(req.body, req.bodyLen, "newPassword", newPw, sizeof(newPw));

    const auth::AuthOutcome o =
        deps_.authManager->transferOwnership(challenge, username, displayName, newPw, "rest");
    auth::CryptoRng::secureZero(newPw, sizeof(newPw));
    if (!o.ok) {
        writeAuthError(resp, o, req.identity.requestId);
        return;
    }
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyBool("ownershipTransferred", true);
    w.keyUInt("ownerUserId", o.userId);
    w.keyBool("allSessionsRevoked", true);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

#if ENABLE_MULTI_USER_MANAGEMENT
void ApiRouter::handleGetUsers(const ApiRequest& req, ApiResponse& resp) {
    if (deps_.authManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "AUTH_UNAVAILABLE", "Auth manager unavailable",
                                      req.identity.requestId);
        return;
    }
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyUInt("maxUsers", app_config::AUTH_MAX_USERS);
    w.key("users");
    w.beginArray();
    for (size_t i = 0U; i < app_config::AUTH_MAX_USERS; ++i) {
        const auth::UserRecord* u = deps_.authManager->getUserManager().getAtSlot(i);
        if (u != nullptr) {
            writeUserSummary(w, *u);
        }
    }
    w.endArray();
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handlePostUsers(const ApiRequest& req, ApiResponse& resp,
                                const security::AuthContext& auth) {
    if (deps_.authManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "AUTH_UNAVAILABLE", "Auth manager unavailable",
                                      req.identity.requestId);
        return;
    }
    if (!validateJsonBody(req, resp, req.identity.requestId)) {
        return;
    }
    char username[24]    = {0};
    char displayName[32] = {0};
    char roleStr[24]     = {0};
    char password[68]    = {0};
    uint32_t ttlSec      = 0UL;
    (void)JsonParser::getString(req.body, req.bodyLen, "username", username, sizeof(username));
    (void)JsonParser::getString(req.body, req.bodyLen, "displayName", displayName,
                                sizeof(displayName));
    (void)JsonParser::getString(req.body, req.bodyLen, "role", roleStr, sizeof(roleStr));
    (void)JsonParser::getString(req.body, req.bodyLen, "password", password, sizeof(password));
    (void)JsonParser::getUInt(req.body, req.bodyLen, "serviceGrantTtlSec", ttlSec);

    auth::UserRole role = auth::UserRole::UROLE_NONE;
    if (!auth::parseUserRole(roleStr, role)) {
        auth::CryptoRng::secureZero(password, sizeof(password));
        ApiResponseHelper::writeError(resp, 400U, "INVALID_ROLE", "Invalid role supplied",
                                      req.identity.requestId);
        return;
    }

    const auth::AuthOutcome o = deps_.authManager->createUserAccount(
        auth.userId, username, displayName, role, password, ttlSec);
    auth::CryptoRng::secureZero(password, sizeof(password));
    if (!o.ok) {
        writeAuthError(resp, o, req.identity.requestId);
        return;
    }
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyUInt("userId", o.userId);
    w.keyString("username", o.username);
    w.keyString("role", auth::userRoleToStr(o.role));
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 201U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetUserById(const ApiRequest& req, ApiResponse& resp, uint32_t targetId) {
    if (deps_.authManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "AUTH_UNAVAILABLE", "Auth manager unavailable",
                                      req.identity.requestId);
        return;
    }
    const auth::UserRecord* u = deps_.authManager->getUserManager().findById(targetId);
    if (u == nullptr) {
        ApiResponseHelper::writeError(resp, 404U, "USER_NOT_FOUND", "User not found",
                                      req.identity.requestId);
        return;
    }
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    writeUserSummary(w, *u);
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handlePatchUserById(const ApiRequest& req, ApiResponse& resp,
                                    const security::AuthContext& auth, uint32_t targetId) {
    if (deps_.authManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "AUTH_UNAVAILABLE", "Auth manager unavailable",
                                      req.identity.requestId);
        return;
    }
    if (!validateJsonBody(req, resp, req.identity.requestId)) {
        return;
    }
    if (JsonParser::hasKey(req.body, req.bodyLen, "role")) {
        char roleStr[24] = {0};
        (void)JsonParser::getString(req.body, req.bodyLen, "role", roleStr, sizeof(roleStr));
        auth::UserRole newRole = auth::UserRole::UROLE_NONE;
        if (!auth::parseUserRole(roleStr, newRole)) {
            ApiResponseHelper::writeError(resp, 400U, "INVALID_ROLE", "Invalid role supplied",
                                          req.identity.requestId);
            return;
        }
        const auth::AuthOutcome o = deps_.authManager->updateUserRole(auth.userId, targetId,
                                                                      newRole);
        if (!o.ok) {
            writeAuthError(resp, o, req.identity.requestId);
            return;
        }
    }
    if (JsonParser::hasKey(req.body, req.bodyLen, "status")) {
        char stStr[16] = {0};
        (void)JsonParser::getString(req.body, req.bodyLen, "status", stStr, sizeof(stStr));
        auth::AccountStatus st = auth::AccountStatus::ACCT_ACTIVE;
        if (strcmp(stStr, "DISABLED") == 0) {
            st = auth::AccountStatus::ACCT_DISABLED;
        } else if (strcmp(stStr, "ACTIVE") != 0) {
            ApiResponseHelper::writeError(resp, 400U, "INVALID_STATUS", "Use ACTIVE or DISABLED",
                                          req.identity.requestId);
            return;
        }
        const auth::AuthOutcome o = deps_.authManager->setUserStatus(auth.userId, targetId, st);
        if (!o.ok) {
            writeAuthError(resp, o, req.identity.requestId);
            return;
        }
    }
    handleGetUserById(req, resp, targetId);
}

void ApiRouter::handleDeleteUserById(const ApiRequest& req, ApiResponse& resp,
                                     const security::AuthContext& auth, uint32_t targetId) {
    if (deps_.authManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "AUTH_UNAVAILABLE", "Auth manager unavailable",
                                      req.identity.requestId);
        return;
    }
    const auth::AuthOutcome o = deps_.authManager->deleteUserAccount(auth.userId, targetId);
    if (!o.ok) {
        writeAuthError(resp, o, req.identity.requestId);
        return;
    }
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyBool("deleted", true);
    w.keyUInt("userId", targetId);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handlePostUserPasswordReset(const ApiRequest& req, ApiResponse& resp,
                                            const security::AuthContext& auth, uint32_t targetId) {
    if (deps_.authManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "AUTH_UNAVAILABLE", "Auth manager unavailable",
                                      req.identity.requestId);
        return;
    }
    if (!validateJsonBody(req, resp, req.identity.requestId)) {
        return;
    }
    char newPw[68] = {0};
    (void)JsonParser::getString(req.body, req.bodyLen, "newPassword", newPw, sizeof(newPw));
    const auth::AuthOutcome o =
        deps_.authManager->adminResetUserPassword(auth.userId, targetId, newPw);
    auth::CryptoRng::secureZero(newPw, sizeof(newPw));
    if (!o.ok) {
        writeAuthError(resp, o, req.identity.requestId);
        return;
    }
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyBool("passwordReset", true);
    w.keyUInt("userId", targetId);
    w.keyBool("sessionsRevoked", true);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handlePostUserSessionsRevoke(const ApiRequest& req, ApiResponse& resp,
                                             const security::AuthContext& auth, uint32_t targetId) {
    if (deps_.authManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "AUTH_UNAVAILABLE", "Auth manager unavailable",
                                      req.identity.requestId);
        return;
    }
    const auth::AuthOutcome o = deps_.authManager->revokeUserSessions(auth.userId, targetId);
    if (!o.ok) {
        writeAuthError(resp, o, req.identity.requestId);
        return;
    }
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyBool("sessionsRevoked", true);
    w.keyUInt("userId", targetId);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}
#endif

void ApiRouter::handleGetSecurityAudit(const ApiRequest& req, ApiResponse& resp) {
    if (deps_.authManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "AUTH_UNAVAILABLE", "Auth manager unavailable",
                                      req.identity.requestId);
        return;
    }
    uint32_t limit = 16UL;
    (void)ApiResponseHelper::getQueryUInt(req.query, "limit", limit);
    if (limit == 0UL || limit > 20UL) {
        limit = 16UL;
    }

    const auth::SecurityAuditService& svc = deps_.authManager->getAuditService();
    const size_t avail                    = svc.getCount();
    const size_t toEmit                   = (avail < limit) ? avail : limit;

    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyUInt("totalRecorded", svc.getTotalRecorded());
    w.keyUInt("suppressedByRateLimit", svc.getSuppressedByRateLimit());
    w.key("events");
    w.beginArray();
    for (size_t i = 0U; i < toEmit; ++i) {
        const auth::SecurityAuditRecord* r = svc.getLatest(i);
        if (r == nullptr) {
            break;
        }
        w.beginObject();
        w.keyUInt("eventId", r->eventId);
        w.keyString("type", auth::securityAuditTypeToStr(r->type));
        w.keyUInt("userId", r->userId);
        w.keyUInt("bootId", r->bootId);
        w.keyUInt("monotonicMs", r->monotonicMs);
        w.keyString("source", r->sourceInterface);
        w.keyBool("success", r->success);
        w.keyString("detail", r->detail);
        w.endObject();
    }
    w.endArray();
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

}  // namespace api
}  // namespace tankview

#else
namespace tankview {
namespace api {
bool ApiRouter::dispatchAuthAndUserRoutes(const char*, const ApiRequest&, ApiResponse&) {
    return false;
}
}  // namespace api
}  // namespace tankview
#endif
