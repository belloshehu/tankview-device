#ifndef TANKVIEW_SECURITY_MIDDLEWARE_H
#define TANKVIEW_SECURITY_MIDDLEWARE_H

#include <stddef.h>
#include <stdint.h>

#include "AuthTypes.h"
#include "HalInterfaces.h"
#include "app_config.h"

namespace tankview {
namespace security {

// Pluggable authentication provider contract (implemented in Phase 10 with PBKDF2 + sessions).
// Phase 9 production MUST use DefaultDenyAuthProvider (never a hardcoded/universal password!).
class IAuthProvider {
public:
    virtual ~IAuthProvider() = default;
    virtual AuthContext authenticate(const RequestIdentity& id) const = 0;
    virtual const char* providerName() const                          = 0;
};

// Production Phase 9 default-deny provider: every incoming network request is unauthenticated
// until Phase 10 full authentication is installed. No temporary universal password exists.
class DefaultDenyAuthProvider : public IAuthProvider {
public:
    AuthContext authenticate(const RequestIdentity& id) const override;
    const char* providerName() const override { return "default_deny_phase9"; }
};

// Strictly isolated test-only mock provider (NEVER wired in production src/main.cpp!).
// Parses deterministic mock header values ONLY when explicitly instantiated by host tests.
class MockTestAuthProvider : public IAuthProvider {
public:
    MockTestAuthProvider();

    void setForcedContext(bool enabled, AuthRole role, const char* principal = "test-user",
                          bool csrfOk = true);
    AuthContext authenticate(const RequestIdentity& id) const override;
    const char* providerName() const override { return "isolated_mock_test"; }

private:
    bool     forced_;
    AuthRole forcedRole_;
    bool     forcedCsrf_;
    char     forcedPrincipal_[32];
};

// Centralized authorization, CORS/Origin validation & security event logging middleware.
class SecurityMiddleware {
public:
    SecurityMiddleware(const IAuthProvider& authProvider, const hal::IClock& clock);

    void setAllowedOriginHost(const char* host);
    void setActiveDeviceIp(const char* ip);
    void setRequireHttpsOrigin(bool requireHttps) { requireHttpsOrigin_ = requireHttps; }

    AuthContext authenticateRequest(const RequestIdentity& id) const;

    // Default-deny role + access-level evaluation (also prepares Phase 10 CSRF hooks)
    AuthDecision authorize(const AuthContext& ctx, EndpointAccessLevel requiredLevel,
                           bool isStateMutation, const char* path,
                           const char* originHeader = nullptr);

    // Restrictive CORS/Origin check (never wildcard '*' on protected endpoints!)
    bool isOriginAllowed(const char* originHeader, EndpointAccessLevel level) const;

    // Bounded security event logging (never logs passwords or auth header values!)
    void logSecurityEvent(SecurityEventType type, const char* clientIp, const char* path,
                          const char* detail);
    size_t getEventCount() const { return eventCount_; }
    const SecurityEventRecord* getLatestEvent(size_t indexFromNewest = 0U) const;
    uint32_t getDeniedCount() const { return deniedCount_; }

    const char* getAuthProviderName() const { return authProvider_.providerName(); }

private:
    static bool roleSatisfiesLevel(AuthRole role, EndpointAccessLevel level);

    const IAuthProvider& authProvider_;
    const hal::IClock&   clock_;
    char                 allowedHost_[48];
    char                 activeDeviceIp_[24];
    bool                 requireHttpsOrigin_;

    SecurityEventRecord  events_[app_config::SECURITY_EVENT_LOG_CAPACITY];
    size_t               eventHead_;
    size_t               eventCount_;
    uint32_t             nextEventId_;
    uint32_t             deniedCount_;
};

}  // namespace security
}  // namespace tankview

#endif  // TANKVIEW_SECURITY_MIDDLEWARE_H
