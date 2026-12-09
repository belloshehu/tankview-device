#ifndef TANKVIEW_AUTHENTICATION_MANAGER_H
#define TANKVIEW_AUTHENTICATION_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#ifdef ARDUINO
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#endif

#include "AuthorizationManager.h"
#include "CsrfProtection.h"
#include "HalInterfaces.h"
#include "LoginRateLimiter.h"
#include "PasswordHasher.h"
#include "PasswordPolicy.h"
#include "PhysicalAuthorizationService.h"
#include "SecurityAuditService.h"
#include "SecurityMiddleware.h"
#include "SessionManager.h"
#include "TimeService.h"
#include "TransportSecurityManager.h"
#include "UserManager.h"
#include "app_config.h"

namespace tankview {
namespace auth {

// Structured Phase 10 Section 27 authentication & authorization result codes
enum class AuthResultCode : uint8_t {
    AUTH_OK = 0,
    AUTH_INVALID_CREDENTIALS,
    AUTH_ACCOUNT_DISABLED,
    AUTH_ACCOUNT_EXPIRED,
    AUTH_RATE_LIMITED,
    AUTH_SESSION_EXPIRED,
    AUTH_SESSION_REVOKED,
    AUTH_PERMISSION_DENIED,
    AUTH_CSRF_FAILED,
    AUTH_PHYSICAL_AUTH_REQUIRED,
    AUTH_SETUP_REQUIRED,
    AUTH_CREDENTIAL_STORAGE_ERROR,
    AUTH_WEAK_PASSWORD,
    AUTH_INVALID_INPUT,
    AUTH_ALREADY_INITIALIZED,
    AUTH_LAST_ADMIN_PROTECTED,
    AUTH_USER_LIMIT_REACHED,
    AUTH_USER_NOT_FOUND,
    AUTH_DUPLICATE_USERNAME,
    AUTH_TRANSPORT_SECURITY_REQUIRED,
    AUTH_WORKER_BUSY,
    AUTH_PASSWORD_CHANGE_REQUIRED
};

inline const char* authResultCodeToStr(AuthResultCode c) {
    switch (c) {
        case AuthResultCode::AUTH_OK:
            return "AUTH_OK";
        case AuthResultCode::AUTH_INVALID_CREDENTIALS:
            return "AUTH_INVALID_CREDENTIALS";
        case AuthResultCode::AUTH_ACCOUNT_DISABLED:
            return "AUTH_ACCOUNT_DISABLED";
        case AuthResultCode::AUTH_ACCOUNT_EXPIRED:
            return "AUTH_ACCOUNT_EXPIRED";
        case AuthResultCode::AUTH_RATE_LIMITED:
            return "AUTH_RATE_LIMITED";
        case AuthResultCode::AUTH_SESSION_EXPIRED:
            return "AUTH_SESSION_EXPIRED";
        case AuthResultCode::AUTH_SESSION_REVOKED:
            return "AUTH_SESSION_REVOKED";
        case AuthResultCode::AUTH_PERMISSION_DENIED:
            return "AUTH_PERMISSION_DENIED";
        case AuthResultCode::AUTH_CSRF_FAILED:
            return "AUTH_CSRF_FAILED";
        case AuthResultCode::AUTH_PHYSICAL_AUTH_REQUIRED:
            return "AUTH_PHYSICAL_AUTH_REQUIRED";
        case AuthResultCode::AUTH_SETUP_REQUIRED:
            return "AUTH_SETUP_REQUIRED";
        case AuthResultCode::AUTH_CREDENTIAL_STORAGE_ERROR:
            return "AUTH_CREDENTIAL_STORAGE_ERROR";
        case AuthResultCode::AUTH_WEAK_PASSWORD:
            return "AUTH_WEAK_PASSWORD";
        case AuthResultCode::AUTH_INVALID_INPUT:
            return "AUTH_INVALID_INPUT";
        case AuthResultCode::AUTH_ALREADY_INITIALIZED:
            return "AUTH_ALREADY_INITIALIZED";
        case AuthResultCode::AUTH_LAST_ADMIN_PROTECTED:
            return "AUTH_LAST_ADMIN_PROTECTED";
        case AuthResultCode::AUTH_USER_LIMIT_REACHED:
            return "AUTH_USER_LIMIT_REACHED";
        case AuthResultCode::AUTH_USER_NOT_FOUND:
            return "AUTH_USER_NOT_FOUND";
        case AuthResultCode::AUTH_DUPLICATE_USERNAME:
            return "AUTH_DUPLICATE_USERNAME";
        case AuthResultCode::AUTH_TRANSPORT_SECURITY_REQUIRED:
            return "AUTH_TRANSPORT_SECURITY_REQUIRED";
        case AuthResultCode::AUTH_WORKER_BUSY:
            return "AUTH_WORKER_BUSY";
        case AuthResultCode::AUTH_PASSWORD_CHANGE_REQUIRED:
            return "PASSWORD_CHANGE_REQUIRED";
        default:
            return "AUTH_ERROR";
    }
}

inline uint16_t authResultToHttpStatus(AuthResultCode c) {
    switch (c) {
        case AuthResultCode::AUTH_OK:
            return 200U;
        case AuthResultCode::AUTH_INVALID_CREDENTIALS:
        case AuthResultCode::AUTH_SESSION_EXPIRED:
        case AuthResultCode::AUTH_SESSION_REVOKED:
            return 401U;
        case AuthResultCode::AUTH_ACCOUNT_DISABLED:
        case AuthResultCode::AUTH_ACCOUNT_EXPIRED:
        case AuthResultCode::AUTH_PERMISSION_DENIED:
        case AuthResultCode::AUTH_CSRF_FAILED:
        case AuthResultCode::AUTH_PHYSICAL_AUTH_REQUIRED:
        case AuthResultCode::AUTH_PASSWORD_CHANGE_REQUIRED:
            return 403U;
        case AuthResultCode::AUTH_USER_NOT_FOUND:
            return 404U;
        case AuthResultCode::AUTH_ALREADY_INITIALIZED:
        case AuthResultCode::AUTH_LAST_ADMIN_PROTECTED:
        case AuthResultCode::AUTH_DUPLICATE_USERNAME:
        case AuthResultCode::AUTH_USER_LIMIT_REACHED:
            return 409U;
        case AuthResultCode::AUTH_WEAK_PASSWORD:
        case AuthResultCode::AUTH_INVALID_INPUT:
            return 400U;
        case AuthResultCode::AUTH_RATE_LIMITED:
            return 429U;
        case AuthResultCode::AUTH_SETUP_REQUIRED:
        case AuthResultCode::AUTH_CREDENTIAL_STORAGE_ERROR:
        case AuthResultCode::AUTH_TRANSPORT_SECURITY_REQUIRED:
        case AuthResultCode::AUTH_WORKER_BUSY:
        default:
            return 503U;
    }
}

struct AuthOutcome {
    bool           ok;
    AuthResultCode code;
    uint16_t       httpStatus;
    uint32_t       retryAfterSec;
    uint32_t       userId;
    UserRole       role;
    bool           mustChangePassword;
    char           username[24];
    char           sessionId[20];
    char           rawTokenHex[app_config::AUTH_TOKEN_BYTES * 2U + 1U];  // Return once, zero after!
    char           csrfTokenHex[app_config::AUTH_CSRF_BYTES * 2U + 1U];
    const char*    detail;
};

struct SecurityTelemetrySnapshot {
    bool                  initialSetupCompleted;
    bool                  singleAdminMode;
    bool                  factoryDefaultActive;
    bool                  credentialStoreCorrupted;
    bool                  nvsEncryptionActive;
    TransportSecurityMode transportMode;
    bool                  authenticatedEndpointsPermitted;
    uint8_t               totalUsers;
    uint8_t               activeAdmins;
    uint8_t               activeSessions;
    uint8_t               activeServiceGrants;
    uint32_t              failedLoginCount;
    uint32_t              rateLimitedCount;
    bool                  loginThrottleActive;
    bool                  physicalAuthActive;
    PhysicalAuthOperation physicalAuthOp;
    uint32_t              physicalAuthRemainingSec;
    uint32_t              auditEventCount;
    uint8_t               workerQueueDepth;
    bool                  workerBusy;
    uint32_t              lastPbkdf2DurationMs;
    uint32_t              pbkdf2Iterations;
};

// Bounded single-concurrency Core 0 PBKDF2 AuthWorker job (Phase 10 Section 36)
enum class AuthWorkType : uint8_t {
    WORK_NONE = 0,
    WORK_LOGIN,
    WORK_PASSWORD_CHANGE
};

enum class AuthWorkState : uint8_t {
    WSTATE_EMPTY = 0,
    WSTATE_PENDING,
    WSTATE_RUNNING,
    WSTATE_DONE
};

struct AuthWorkItem {
    uint32_t          jobId;
    AuthWorkType      type;
    AuthWorkState     state;
    uint32_t          actorUserId;
    SessionAuthMethod method;
    char              username[24];
    char              password[app_config::AUTH_MAX_PASSWORD_LEN + 1U];
    char              newPassword[app_config::AUTH_MAX_PASSWORD_LEN + 1U];
    char              clientIp[40];
    char              sessionId[20];
    AuthOutcome       outcome;
};

// Centralized offline-first AuthenticationManager (Phase 10 Sections 3-36).
// Coordinates PasswordHasher, UserManager, SessionManager, LoginRateLimiter,
// PhysicalAuthorizationService, SecurityAuditService, TransportSecurityManager,
// and the Core 0 bounded single-concurrency AuthWorker queue.
class AuthenticationManager {
public:
    AuthenticationManager(const hal::IClock& clock, PasswordHasher& hasher,
                          UserManager& userManager, SessionManager& sessionManager,
                          LoginRateLimiter& loginRateLimiter,
                          PhysicalAuthorizationService& physicalAuth,
                          SecurityAuditService& auditService,
                          TransportSecurityManager& transportSecurity,
                          const timesvc::TimeService* timeService = nullptr);
    ~AuthenticationManager();

    bool init(const char* deviceId = nullptr);
    void setDeviceId(const char* deviceId);
    void setRequirePhysicalAuthForSetup(bool required) { requirePhysForSetup_ = required; }
    void setAllowedOriginHost(const char* host);

    // First-time administrator setup (fails closed if already initialized OR corrupted!)
    AuthOutcome completeInitialSetup(const char* username, const char* displayName,
                                     const char* password, const char* physicalChallenge,
                                     const char* clientIp, SessionAuthMethod method);

    // Local login (generic error on unknown user vs wrong password; dummy PBKDF2 prevents timing leak)
    AuthOutcome authenticateCredentials(const char* username, const char* password,
                                        SessionAuthMethod method, const char* clientIp,
                                        const char* existingSessionToRotate = nullptr);

    // BLE-scoped login for links already encrypted with LE Secure Connections + MITM
    // (decouples BLE auth from HTTP tv_tls provisioning while preserving PBKDF2, rate limits & audit).
    AuthOutcome authenticateCredentialsForBle(const char* username, const char* password,
                                              const char* peerId,
                                              const char* existingSessionToRotate = nullptr);

    // Optional hook invoked during transferOwnership() to wipe Wi-Fi creds, rotate AP secret,
    // clear BLE bonds, clear TLS cert/key, and increment cloud claim epoch.
    using OwnershipCleanupCallback = void (*)(void* ctx);
    void setOwnershipCleanupCallback(OwnershipCleanupCallback cb, void* ctx) {
        ownershipCleanupCb_  = cb;
        ownershipCleanupCtx_ = ctx;
    }

    AuthOutcome logoutSession(const char* sessionId, const char* sourceIf = "rest");

    AuthOutcome changeOwnPassword(uint32_t userId, const char* currentSessionId,
                                  const char* currentPassword, const char* newPassword,
                                  const char* clientIp, SessionAuthMethod method);

    // Administrative user management
    AuthOutcome createUserAccount(uint32_t actorUserId, const char* username,
                                  const char* displayName, UserRole role, const char* password,
                                  uint32_t serviceGrantTtlSec = 0U);
    AuthOutcome updateUserRole(uint32_t actorUserId, uint32_t targetUserId, UserRole newRole);
    AuthOutcome setUserStatus(uint32_t actorUserId, uint32_t targetUserId, AccountStatus status);
    AuthOutcome adminResetUserPassword(uint32_t actorUserId, uint32_t targetUserId,
                                       const char* newPassword);
    AuthOutcome deleteUserAccount(uint32_t actorUserId, uint32_t targetUserId);
    AuthOutcome revokeUserSessions(uint32_t actorUserId, uint32_t targetUserId);
    AuthOutcome revokeSessionById(uint32_t actorUserId, const char* sessionId, bool isAdmin);
    size_t revokeAllSessions(uint32_t actorUserId, const char* sourceIf = "glcd");

    // Offline physical recovery & ownership transfer (NEVER erases calibrations/history/lockouts!)
    AuthOutcome completePasswordRecovery(const char* physicalChallenge, const char* newPassword,
                                         const char* fallbackUsernameIfCorrupted = "admin",
                                         const char* sourceIf                    = "rest");
    AuthOutcome transferOwnership(const char* physicalChallenge, const char* newAdminUsername,
                                  const char* newDisplayName, const char* newPassword,
                                  const char* sourceIf = "rest");

    // Core 0 bounded single-concurrency PBKDF2 AuthWorker queue (depth 4)
    uint32_t enqueueAsyncLogin(const char* username, const char* password, SessionAuthMethod method,
                               const char* clientIp);
    bool processWorkerStep();
    bool popCompletedWork(uint32_t jobId, AuthOutcome& outOutcome);
    uint8_t getWorkerQueueDepth() const;

    // Periodic housekeeping (call from Core 0 NetworkTask / AuthWorker)
    void tick();

    // Direct session & token helpers for LocalAuthProvider, ApiRouter, CommandGateway & WS
    SessionValidationResult validateBearerToken(const char* tokenHex, bool extendIdle = true);
    SessionValidationResult validateCookieToken(const char* tokenHex, bool extendIdle = true);
    SessionValidationResult revalidateSessionId(const char* sessionId, bool extendIdle = false);
    bool issueWsTicket(const char* sessionId, char* outTicketHex, size_t maxLen);
    SessionValidationResult consumeWsTicket(const char* ticketHex);

    UserManager& getUserManager() { return users_; }
    const UserManager& getUserManager() const { return users_; }
    SessionManager& getSessionManager() { return sessions_; }
    const SessionManager& getSessionManager() const { return sessions_; }
    LoginRateLimiter& getLoginRateLimiter() { return rateLimiter_; }
    PhysicalAuthorizationService& getPhysicalAuth() { return physAuth_; }
    const PhysicalAuthorizationService& getPhysicalAuth() const { return physAuth_; }
    SecurityAuditService& getAuditService() { return audit_; }
    const SecurityAuditService& getAuditService() const { return audit_; }
    TransportSecurityManager& getTransportSecurity() { return transport_; }
    const TransportSecurityManager& getTransportSecurity() const { return transport_; }
    const char* getAllowedOriginHost() const { return allowedHost_; }

    SecurityTelemetrySnapshot getTelemetrySnapshot() const;

    static security::AuthRole mapUserRoleToSecurityRole(UserRole r);
    static UserRole mapSecurityRoleToUserRole(security::AuthRole r);

private:
    bool lock(uint32_t timeoutMs = 50U) const;
    void unlock() const;
    uint32_t getBootId() const;
    uint64_t getCurrentEpochSec() const;
    void performDummyPbkdf2Verify(const char* password, size_t len);
    AuthResultCode mapUserOpError(UserOpStatus st) const;

    const hal::IClock&            clock_;
    PasswordHasher&               hasher_;
    UserManager&                  users_;
    SessionManager&               sessions_;
    LoginRateLimiter&             rateLimiter_;
    PhysicalAuthorizationService& physAuth_;
    SecurityAuditService&         audit_;
    TransportSecurityManager&     transport_;
    const timesvc::TimeService*   timeSvc_;

    char                          deviceId_[32];
    char                          allowedHost_[48];
    bool                          requirePhysForSetup_;
    OwnershipCleanupCallback      ownershipCleanupCb_;
    void*                         ownershipCleanupCtx_;
    PasswordHashRecord            dummyHash_;

    // Core 0 bounded single-concurrency PBKDF2 worker queue
    AuthWorkItem                  workQueue_[app_config::AUTH_WORKER_QUEUE_DEPTH];
    uint32_t                      nextJobId_;
    bool                          workerBusy_;
    uint32_t                      lastPbkdf2DurationMs_;

#ifdef ARDUINO
    mutable SemaphoreHandle_t     mtx_;
#endif
};

// Concrete Phase 10 IAuthProvider replacing Phase 9 DefaultDenyAuthProvider in production!
// Validates HttpOnly session cookies, API Bearer tokens, and single-use WS tickets against
// AuthenticationManager + SessionManager + CsrfProtection.
class LocalAuthProvider : public security::IAuthProvider {
public:
    explicit LocalAuthProvider(AuthenticationManager& authManager);

    security::AuthContext authenticate(const security::RequestIdentity& id) const override;
    const char* providerName() const override { return "local_pbkdf2_session_phase10"; }

private:
    static bool extractCookieValue(const char* cookieHeader, const char* name, char* outVal,
                                   size_t maxLen);

    AuthenticationManager& authMgr_;
};

}  // namespace auth
}  // namespace tankview

#endif  // TANKVIEW_AUTHENTICATION_MANAGER_H
