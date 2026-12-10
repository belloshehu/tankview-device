#include "AuthenticationManager.h"

#include <string.h>

#include "CryptoRng.h"

namespace tankview {
namespace auth {

namespace {

AuthOutcome makeErrorOutcome(AuthResultCode code, const char* detail, uint32_t retrySec = 0U) {
    AuthOutcome o{};
    o.ok            = false;
    o.code          = code;
    o.httpStatus    = authResultToHttpStatus(code);
    o.retryAfterSec = retrySec;
    o.detail        = detail;
    return o;
}

#if ENABLE_SINGLE_ADMIN_MODE
// Precomputed salted PBKDF2-HMAC-SHA256 (50,000 iterations) of temporary factory setup credential.
// Zero plaintext credentials stored in firmware source, binary, or NVS (AGENTS.md Sec 3.4 Rule 17).
PasswordHashRecord buildFactorySetupCredentialRecord() {
    static const uint8_t kFactorySalt[app_config::AUTH_SALT_BYTES] = {
        0x54, 0x56, 0x32, 0x46, 0x41, 0x43, 0x54, 0x4F,
        0x52, 0x59, 0x53, 0x45, 0x54, 0x55, 0x50, 0x01};
    static const uint8_t kFactoryHash[app_config::AUTH_HASH_BYTES] = {
        0xF9, 0xE8, 0x60, 0x12, 0x92, 0x61, 0x45, 0xAE,
        0x41, 0x01, 0xD5, 0x4B, 0xBF, 0x4F, 0x5E, 0x6D,
        0x2D, 0xE3, 0x15, 0xEA, 0x4C, 0xC8, 0x4D, 0xFC,
        0x93, 0xEA, 0x47, 0xCB, 0x6E, 0x5E, 0x5C, 0x1F};
    PasswordHashRecord rec{};
    rec.algorithm          = PasswordHashAlgorithm::ALG_PBKDF2_HMAC_SHA256;
    rec.paramSchemaVersion = 1U;
    rec.iterations         = 50000UL;
    memcpy(rec.salt, kFactorySalt, sizeof(kFactorySalt));
    memcpy(rec.hash, kFactoryHash, sizeof(kFactoryHash));
    return rec;
}
#endif

}  // namespace

AuthenticationManager::AuthenticationManager(const hal::IClock& clock, PasswordHasher& hasher,
                                             UserManager& userManager,
                                             SessionManager& sessionManager,
                                             LoginRateLimiter& loginRateLimiter,
                                             PhysicalAuthorizationService& physicalAuth,
                                             SecurityAuditService& auditService,
                                             TransportSecurityManager& transportSecurity,
                                             const timesvc::TimeService* timeService)
    : clock_(clock),
      hasher_(hasher),
      users_(userManager),
      sessions_(sessionManager),
      rateLimiter_(loginRateLimiter),
      physAuth_(physicalAuth),
      audit_(auditService),
      transport_(transportSecurity),
      timeSvc_(timeService),
      requirePhysForSetup_(true),
      ownershipCleanupCb_(nullptr),
      ownershipCleanupCtx_(nullptr),
      nextJobId_(1UL),
      workerBusy_(false),
      lastPbkdf2DurationMs_(0UL)
#ifdef ARDUINO
      ,
      mtx_(nullptr)
#endif
{
    memset(deviceId_, 0, sizeof(deviceId_));
    memset(allowedHost_, 0, sizeof(allowedHost_));
    memset(&dummyHash_, 0, sizeof(dummyHash_));
    memset(workQueue_, 0, sizeof(workQueue_));
}

AuthenticationManager::~AuthenticationManager() {
    for (size_t i = 0U; i < app_config::AUTH_WORKER_QUEUE_DEPTH; ++i) {
        CryptoRng::secureZero(&workQueue_[i], sizeof(workQueue_[i]));
    }
#ifdef ARDUINO
    if (mtx_ != nullptr) {
        vSemaphoreDelete(mtx_);
        mtx_ = nullptr;
    }
#endif
}

bool AuthenticationManager::lock(uint32_t timeoutMs) const {
#ifdef ARDUINO
    if (mtx_ == nullptr) {
        return true;
    }
    return xSemaphoreTake(mtx_, pdMS_TO_TICKS(timeoutMs)) == pdTRUE;
#else
    (void)timeoutMs;
    return true;
#endif
}

void AuthenticationManager::unlock() const {
#ifdef ARDUINO
    if (mtx_ != nullptr) {
        xSemaphoreGive(mtx_);
    }
#endif
}

uint32_t AuthenticationManager::getBootId() const {
    return (timeSvc_ != nullptr) ? timeSvc_->getBootId() : 1UL;
}

uint64_t AuthenticationManager::getCurrentEpochSec() const {
    if (timeSvc_ == nullptr) {
        return 0ULL;
    }
    const timesvc::TimeStampRecord ts = timeSvc_->now();
    return (ts.validity == timesvc::TimeValidity::VALID_SYNCED) ? ts.wallClockEpochSec : 0ULL;
}

void AuthenticationManager::setDeviceId(const char* deviceId) {
    memset(deviceId_, 0, sizeof(deviceId_));
    if (deviceId != nullptr) {
        strncpy(deviceId_, deviceId, sizeof(deviceId_) - 1U);
    }
}

void AuthenticationManager::setAllowedOriginHost(const char* host) {
    memset(allowedHost_, 0, sizeof(allowedHost_));
    if (host != nullptr) {
        strncpy(allowedHost_, host, sizeof(allowedHost_) - 1U);
    }
}

bool AuthenticationManager::init(const char* deviceId) {
#ifdef ARDUINO
    if (mtx_ == nullptr) {
        mtx_ = xSemaphoreCreateRecursiveMutex();
        if (mtx_ == nullptr) {
            return false;
        }
    }
#endif
    if (deviceId != nullptr) {
        setDeviceId(deviceId);
    }

    // Prepare dummy hash record for constant-time missing-user login timing equalization
    dummyHash_.algorithm          = PasswordHashAlgorithm::ALG_PBKDF2_HMAC_SHA256;
    dummyHash_.paramSchemaVersion = 1U;
    dummyHash_.iterations         = hasher_.getDefaultIterations();
    memset(dummyHash_.salt, 0x5A, sizeof(dummyHash_.salt));
    memset(dummyHash_.hash, 0xA5, sizeof(dummyHash_.hash));

    transport_.evaluateProvisioningStatus();
    const CredentialLoadReport rep = users_.loadFromStorage();
    if (rep.state == CredentialStoreState::CSTORE_CORRUPTED) {
        audit_.recordEvent(SecurityAuditEventType::AUDIT_CREDENTIAL_CORRUPTION, 0UL, "boot", false,
                           "credential_store_crc_failed", true);
        return false;
    }
    return (rep.state == CredentialStoreState::CSTORE_VALID ||
            rep.state == CredentialStoreState::CSTORE_UNINITIALIZED);
}

void AuthenticationManager::performDummyPbkdf2Verify(const char* password, size_t len) {
    const hal::TimeMs t0 = clock_.millis();
    (void)hasher_.verifyPassword((password != nullptr) ? password : "", len, dummyHash_);
    lastPbkdf2DurationMs_ = static_cast<uint32_t>(clock_.millis() - t0);
}

AuthResultCode AuthenticationManager::mapUserOpError(UserOpStatus st) const {
    switch (st) {
        case UserOpStatus::UOP_OK:
            return AuthResultCode::AUTH_OK;
        case UserOpStatus::UOP_INVALID_USERNAME:
            return AuthResultCode::AUTH_INVALID_INPUT;
        case UserOpStatus::UOP_DUPLICATE_USERNAME:
            return AuthResultCode::AUTH_DUPLICATE_USERNAME;
        case UserOpStatus::UOP_USER_NOT_FOUND:
            return AuthResultCode::AUTH_USER_NOT_FOUND;
        case UserOpStatus::UOP_USER_LIMIT_REACHED:
            return AuthResultCode::AUTH_USER_LIMIT_REACHED;
        case UserOpStatus::UOP_LAST_ADMIN_PROTECTED:
            return AuthResultCode::AUTH_LAST_ADMIN_PROTECTED;
        case UserOpStatus::UOP_CORRUPTED_STORAGE:
        case UserOpStatus::UOP_STORAGE_ERROR:
        default:
            return AuthResultCode::AUTH_CREDENTIAL_STORAGE_ERROR;
    }
}

AuthOutcome AuthenticationManager::completeInitialSetup(const char* username,
                                                        const char* displayName,
                                                        const char* password,
                                                        const char* physicalChallenge,
                                                        const char* clientIp,
                                                        SessionAuthMethod method) {
    if (!transport_.areAuthenticatedEndpointsPermitted()) {
        return makeErrorOutcome(AuthResultCode::AUTH_TRANSPORT_SECURITY_REQUIRED,
                                "https_required_for_setup");
    }
    if (!lock()) {
        return makeErrorOutcome(AuthResultCode::AUTH_WORKER_BUSY, "auth_lock_timeout");
    }

    if (users_.isCorrupted()) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_CREDENTIAL_STORAGE_ERROR,
                                "corrupted_requires_physical_recovery");
    }
    if (users_.isInitialSetupCompleted()) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_ALREADY_INITIALIZED, "setup_already_done");
    }
    if (username == nullptr || password == nullptr || !PasswordPolicy::validateUsername(username)) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_INVALID_INPUT, "invalid_username");
    }

    const size_t pwLen = strlen(password);
    const PasswordPolicyError pe =
        PasswordPolicy::validate(password, pwLen, username, deviceId_);
    if (pe != PasswordPolicyError::PWD_OK) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_WEAK_PASSWORD, passwordPolicyErrorToStr(pe));
    }

    if (requirePhysForSetup_) {
        const PhysicalAuthVerifyStatus pvs = physAuth_.consumeAuthorization(
            PhysicalAuthOperation::PHYS_OP_INITIAL_ADMIN_SETUP, physicalChallenge);
        if (pvs != PhysicalAuthVerifyStatus::PVERIFY_OK) {
            audit_.recordEvent(SecurityAuditEventType::AUDIT_PHYSICAL_AUTH, 0UL, "setup", false,
                               "setup_physical_auth_failed");
            unlock();
            return makeErrorOutcome(AuthResultCode::AUTH_PHYSICAL_AUTH_REQUIRED,
                                    "physical_challenge_required");
        }
        audit_.recordEvent(SecurityAuditEventType::AUDIT_PHYSICAL_AUTH, 0UL, "setup", true,
                           "setup_physical_auth_verified", true);
    }

    PasswordHashRecord hashRec{};
    const hal::TimeMs t0 = clock_.millis();
    const bool hashed    = hasher_.hashPassword(password, pwLen, hashRec);
    lastPbkdf2DurationMs_ = static_cast<uint32_t>(clock_.millis() - t0);
    if (!hashed) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_CREDENTIAL_STORAGE_ERROR, "hash_failed");
    }

    uint32_t adminId = 0UL;
    const UserOpStatus ust = users_.createInitialAdmin(
        username, (displayName != nullptr && displayName[0] != '\0') ? displayName : username,
        hashRec, getBootId(), getCurrentEpochSec(), adminId);
    CryptoRng::secureZero(&hashRec, sizeof(hashRec));
    if (ust != UserOpStatus::UOP_OK) {
        unlock();
        return makeErrorOutcome(mapUserOpError(ust), "initial_admin_persist_failed");
    }

    const UserRecord* admin = users_.findById(adminId);
    AuthOutcome out{};
    out.ok         = true;
    out.code       = AuthResultCode::AUTH_OK;
    out.httpStatus = 201U;
    out.userId     = adminId;
    out.role       = UserRole::UROLE_ADMINISTRATOR;
    out.detail     = "initial_admin_created";
    if (admin != nullptr) {
        strncpy(out.username, admin->username, sizeof(out.username) - 1U);
        const SessionCreateResult scr = sessions_.createSession(*admin, method, clientIp);
        if (scr.ok) {
            strncpy(out.sessionId, scr.sessionId, sizeof(out.sessionId) - 1U);
            strncpy(out.rawTokenHex, scr.rawTokenHex, sizeof(out.rawTokenHex) - 1U);
            strncpy(out.csrfTokenHex, scr.csrfTokenHex, sizeof(out.csrfTokenHex) - 1U);
        }
    }

    audit_.recordEvent(SecurityAuditEventType::AUDIT_INITIAL_ADMIN_SETUP, adminId, "setup", true,
                       "initial_admin_configured", true);
    unlock();
    return out;
}

AuthOutcome AuthenticationManager::authenticateCredentialsForBle(
    const char* username, const char* password, const char* peerId,
    const char* existingSessionToRotate) {
    if (!lock()) {
        return makeErrorOutcome(AuthResultCode::AUTH_WORKER_BUSY, "auth_lock_timeout");
    }
    if (users_.isCorrupted()) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_CREDENTIAL_STORAGE_ERROR,
                                "credential_store_corrupted");
    }
    const char* ip = (peerId != nullptr) ? peerId : "ble";
    if (!users_.isInitialSetupCompleted()) {
#if ENABLE_SINGLE_ADMIN_MODE
        const char* loginUser = (username != nullptr && username[0] != '\0') ? username : "admin";
        if (password == nullptr || password[0] == '\0') {
            unlock();
            return makeErrorOutcome(AuthResultCode::AUTH_INVALID_CREDENTIALS, "invalid_credentials");
        }
        const LoginThrottleResult rl = rateLimiter_.checkAllowed(loginUser, ip);
        if (!rl.allowed) {
            audit_.recordEvent(SecurityAuditEventType::AUDIT_RATE_LIMITED, 0UL, ip, false,
                               rl.scope);
            unlock();
            return makeErrorOutcome(AuthResultCode::AUTH_RATE_LIMITED, "login_rate_limited",
                                    rl.retryAfterSec);
        }
        const bool userIsAdmin = (strcmp(loginUser, "admin") == 0);
        const PasswordHashRecord factoryHash = buildFactorySetupCredentialRecord();
        const hal::TimeMs t0 = clock_.millis();
        const bool pwValid   = hasher_.verifyPassword(password, strlen(password), factoryHash);
        lastPbkdf2DurationMs_ = static_cast<uint32_t>(clock_.millis() - t0);
        if (!userIsAdmin || !pwValid) {
            rateLimiter_.recordFailure(loginUser, ip);
            audit_.recordEvent(SecurityAuditEventType::AUDIT_LOGIN_FAILED, 0UL, ip, false,
                               "ble_factory_temp_login_failed");
            unlock();
            return makeErrorOutcome(AuthResultCode::AUTH_INVALID_CREDENTIALS, "invalid_credentials");
        }
        rateLimiter_.recordSuccess(loginUser, ip);
        const SessionCreateResult scr = sessions_.createFactorySetupSession(
            SessionAuthMethod::SESS_BEARER_API, ip, existingSessionToRotate);
        if (!scr.ok) {
            unlock();
            return makeErrorOutcome(AuthResultCode::AUTH_CREDENTIAL_STORAGE_ERROR, scr.errorReason);
        }
        AuthOutcome out{};
        out.ok                 = true;
        out.code               = AuthResultCode::AUTH_OK;
        out.httpStatus         = 200U;
        out.userId             = 1UL;
        out.role               = UserRole::UROLE_ADMINISTRATOR;
        out.mustChangePassword = true;
        out.detail             = "factory_password_change_required";
        strncpy(out.username, "admin", sizeof(out.username) - 1U);
        strncpy(out.sessionId, scr.sessionId, sizeof(out.sessionId) - 1U);
        strncpy(out.rawTokenHex, scr.rawTokenHex, sizeof(out.rawTokenHex) - 1U);
        strncpy(out.csrfTokenHex, scr.csrfTokenHex, sizeof(out.csrfTokenHex) - 1U);
        audit_.recordEvent(SecurityAuditEventType::AUDIT_LOGIN_SUCCESS, 1UL, ip, true,
                           "ble_factory_temp_session_started", true);
        unlock();
        return out;
#else
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_SETUP_REQUIRED, "initial_setup_required");
#endif
    }
    if (username == nullptr || password == nullptr || username[0] == '\0' || password[0] == '\0') {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_INVALID_CREDENTIALS, "invalid_credentials");
    }
    const LoginThrottleResult rl = rateLimiter_.checkAllowed(username, ip);
    if (!rl.allowed) {
        audit_.recordEvent(SecurityAuditEventType::AUDIT_RATE_LIMITED, 0UL, ip, false, rl.scope);
        AuthOutcome out = makeErrorOutcome(AuthResultCode::AUTH_RATE_LIMITED, "login_rate_limited",
                                           rl.retryAfterSec);
        unlock();
        return out;
    }

    users_.refreshAccountExpirations(getCurrentEpochSec());
    const UserRecord* user = users_.findByUsername(username);
    const size_t pwLen     = strlen(password);
    bool verified          = false;
    const hal::TimeMs t0   = clock_.millis();
    if (user != nullptr && user->status == AccountStatus::ACCT_ACTIVE) {
        verified = hasher_.verifyPassword(password, pwLen, user->passwordHash);
    } else {
        performDummyPbkdf2Verify(password, pwLen);
    }
    lastPbkdf2DurationMs_ = static_cast<uint32_t>(clock_.millis() - t0);

    if (!verified || user == nullptr) {
        rateLimiter_.recordFailure(username, ip);
        audit_.recordEvent(SecurityAuditEventType::AUDIT_LOGIN_FAILED,
                           (user != nullptr) ? user->userId : 0UL, ip, false, "ble_login_failed");
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_INVALID_CREDENTIALS, "invalid_credentials");
    }

    const SessionCreateResult scr = sessions_.createSession(
        *user, SessionAuthMethod::SESS_BEARER_API, ip, existingSessionToRotate);
    if (!scr.ok) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_CREDENTIAL_STORAGE_ERROR, scr.errorReason);
    }
    rateLimiter_.recordSuccess(username, ip);
    audit_.recordEvent(SecurityAuditEventType::AUDIT_LOGIN_SUCCESS, user->userId, ip, true,
                       "ble_login_ok");

    AuthOutcome out{};
    out.ok         = true;
    out.code       = AuthResultCode::AUTH_OK;
    out.httpStatus = 200U;
    out.userId     = user->userId;
    out.role       = user->role;
    out.detail     = "login_ok";
    strncpy(out.username, user->username, sizeof(out.username) - 1U);
    strncpy(out.sessionId, scr.sessionId, sizeof(out.sessionId) - 1U);
    strncpy(out.rawTokenHex, scr.rawTokenHex, sizeof(out.rawTokenHex) - 1U);
    strncpy(out.csrfTokenHex, scr.csrfTokenHex, sizeof(out.csrfTokenHex) - 1U);
    unlock();
    return out;
}

AuthOutcome AuthenticationManager::authenticateCredentials(const char* username,
                                                           const char* password,
                                                           SessionAuthMethod method,
                                                           const char* clientIp,
                                                           const char* existingSessionToRotate) {
    if (!transport_.areAuthenticatedEndpointsPermitted()) {
        return makeErrorOutcome(AuthResultCode::AUTH_TRANSPORT_SECURITY_REQUIRED,
                                "https_required_for_login");
    }
    if (!lock()) {
        return makeErrorOutcome(AuthResultCode::AUTH_WORKER_BUSY, "auth_lock_timeout");
    }

    if (users_.isCorrupted()) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_CREDENTIAL_STORAGE_ERROR,
                                "credential_store_corrupted");
    }
    if (!users_.isInitialSetupCompleted()) {
#if ENABLE_SINGLE_ADMIN_MODE
        const char* loginUser = (username != nullptr && username[0] != '\0') ? username : "admin";
        if (password == nullptr || password[0] == '\0') {
            unlock();
            return makeErrorOutcome(AuthResultCode::AUTH_INVALID_CREDENTIALS, "invalid_credentials");
        }
        const LoginThrottleResult rl = rateLimiter_.checkAllowed(loginUser, clientIp);
        if (!rl.allowed) {
            audit_.recordEvent(SecurityAuditEventType::AUDIT_RATE_LIMITED, 0UL, "login", false,
                               rl.scope);
            unlock();
            return makeErrorOutcome(AuthResultCode::AUTH_RATE_LIMITED, "login_rate_limited",
                                    rl.retryAfterSec);
        }
        const bool userIsAdmin = (strcmp(loginUser, "admin") == 0);
        const PasswordHashRecord factoryHash = buildFactorySetupCredentialRecord();
        const hal::TimeMs t0 = clock_.millis();
        const bool pwValid   = hasher_.verifyPassword(password, strlen(password), factoryHash);
        lastPbkdf2DurationMs_ = static_cast<uint32_t>(clock_.millis() - t0);
        if (!userIsAdmin || !pwValid) {
            rateLimiter_.recordFailure(loginUser, clientIp);
            audit_.recordEvent(SecurityAuditEventType::AUDIT_LOGIN_FAILED, 0UL, "login", false,
                               "factory_temp_login_failed");
            unlock();
            return makeErrorOutcome(AuthResultCode::AUTH_INVALID_CREDENTIALS, "invalid_credentials");
        }
        rateLimiter_.recordSuccess(loginUser, clientIp);
        const SessionCreateResult scr =
            sessions_.createFactorySetupSession(method, clientIp, existingSessionToRotate);
        if (!scr.ok) {
            unlock();
            return makeErrorOutcome(AuthResultCode::AUTH_CREDENTIAL_STORAGE_ERROR, scr.errorReason);
        }
        AuthOutcome out{};
        out.ok                 = true;
        out.code               = AuthResultCode::AUTH_OK;
        out.httpStatus         = 200U;
        out.userId             = 1UL;
        out.role               = UserRole::UROLE_ADMINISTRATOR;
        out.mustChangePassword = true;
        out.detail             = "factory_password_change_required";
        strncpy(out.username, "admin", sizeof(out.username) - 1U);
        strncpy(out.sessionId, scr.sessionId, sizeof(out.sessionId) - 1U);
        strncpy(out.rawTokenHex, scr.rawTokenHex, sizeof(out.rawTokenHex) - 1U);
        strncpy(out.csrfTokenHex, scr.csrfTokenHex, sizeof(out.csrfTokenHex) - 1U);
        audit_.recordEvent(SecurityAuditEventType::AUDIT_LOGIN_SUCCESS, 1UL, "login", true,
                           "factory_temp_session_started", true);
        unlock();
        return out;
#else
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_SETUP_REQUIRED, "initial_setup_required");
#endif
    }
    if (username == nullptr || password == nullptr || username[0] == '\0' || password[0] == '\0') {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_INVALID_CREDENTIALS, "invalid_credentials");
    }

    const LoginThrottleResult rl = rateLimiter_.checkAllowed(username, clientIp);
    if (!rl.allowed) {
        audit_.recordEvent(SecurityAuditEventType::AUDIT_RATE_LIMITED, 0UL, "login", false,
                           rl.scope);
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_RATE_LIMITED, "login_rate_limited",
                                rl.retryAfterSec);
    }

    users_.refreshAccountExpirations(getCurrentEpochSec());
    const size_t pwLen     = strlen(password);
    const UserRecord* user = users_.findByUsername(username);
    if (user == nullptr) {
        // Equalize timing to prevent username enumeration!
        performDummyPbkdf2Verify(password, pwLen);
        rateLimiter_.recordFailure(username, clientIp);
        audit_.recordEvent(SecurityAuditEventType::AUDIT_LOGIN_FAILED, 0UL, "login", false,
                           "invalid_credentials");
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_INVALID_CREDENTIALS, "invalid_credentials");
    }

    // Always verify password hash even if disabled/expired to avoid leaking status before auth!
    const hal::TimeMs t0 = clock_.millis();
    const bool pwValid   = hasher_.verifyPassword(password, pwLen, user->passwordHash);
    lastPbkdf2DurationMs_ = static_cast<uint32_t>(clock_.millis() - t0);

    if (!pwValid) {
        rateLimiter_.recordFailure(username, clientIp);
        audit_.recordEvent(SecurityAuditEventType::AUDIT_LOGIN_FAILED, user->userId, "login", false,
                           "invalid_credentials");
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_INVALID_CREDENTIALS, "invalid_credentials");
    }

    if (user->status == AccountStatus::ACCT_DISABLED) {
        audit_.recordEvent(SecurityAuditEventType::AUDIT_LOGIN_FAILED, user->userId, "login", false,
                           "account_disabled");
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_ACCOUNT_DISABLED, "account_disabled");
    }
    if (user->status == AccountStatus::ACCT_EXPIRED) {
        audit_.recordEvent(SecurityAuditEventType::AUDIT_LOGIN_FAILED, user->userId, "login", false,
                           "account_expired");
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_ACCOUNT_EXPIRED, "account_expired");
    }

    rateLimiter_.recordSuccess(username, clientIp);
    const SessionCreateResult scr =
        sessions_.createSession(*user, method, clientIp, existingSessionToRotate);
    if (!scr.ok) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_CREDENTIAL_STORAGE_ERROR, scr.errorReason);
    }

    AuthOutcome out{};
    out.ok         = true;
    out.code       = AuthResultCode::AUTH_OK;
    out.httpStatus = 200U;
    out.userId     = user->userId;
    out.role       = user->role;
    out.detail     = "login_succeeded";
    strncpy(out.username, user->username, sizeof(out.username) - 1U);
    strncpy(out.sessionId, scr.sessionId, sizeof(out.sessionId) - 1U);
    strncpy(out.rawTokenHex, scr.rawTokenHex, sizeof(out.rawTokenHex) - 1U);
    strncpy(out.csrfTokenHex, scr.csrfTokenHex, sizeof(out.csrfTokenHex) - 1U);

    audit_.recordEvent(SecurityAuditEventType::AUDIT_LOGIN_SUCCESS, user->userId, "login", true,
                       (method == SessionAuthMethod::SESS_COOKIE_BROWSER) ? "cookie_session"
                                                                          : "bearer_session",
                       true);
    unlock();
    return out;
}

AuthOutcome AuthenticationManager::logoutSession(const char* sessionId, const char* sourceIf) {
    if (!lock()) {
        return makeErrorOutcome(AuthResultCode::AUTH_WORKER_BUSY, "auth_lock_timeout");
    }
    uint32_t uid = 0UL;
    const SessionValidationResult vr = sessions_.validateSessionId(sessionId, false);
    if (vr.valid) {
        uid = vr.session.userId;
    }
    (void)sessions_.revokeSessionById(sessionId);
    audit_.recordEvent(SecurityAuditEventType::AUDIT_LOGOUT, uid,
                       (sourceIf != nullptr) ? sourceIf : "rest", true, "session_logged_out", true);
    AuthOutcome out{};
    out.ok         = true;
    out.code       = AuthResultCode::AUTH_OK;
    out.httpStatus = 200U;
    out.userId     = uid;
    out.detail     = "logged_out";
    unlock();
    return out;
}

AuthOutcome AuthenticationManager::changeOwnPassword(uint32_t userId, const char* currentSessionId,
                                                     const char* currentPassword,
                                                     const char* newPassword, const char* clientIp,
                                                     SessionAuthMethod method) {
    if (!lock()) {
        return makeErrorOutcome(AuthResultCode::AUTH_WORKER_BUSY, "auth_lock_timeout");
    }
    if (currentPassword == nullptr || newPassword == nullptr) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_INVALID_INPUT, "missing_password");
    }

#if ENABLE_SINGLE_ADMIN_MODE
    // Phase 18.1: First-time password change from restricted temporary factory session
    if (!users_.isInitialSetupCompleted()) {
        const SessionValidationResult svr = sessions_.validateSessionId(currentSessionId, false);
        if (!svr.valid || !svr.session.mustChangePassword) {
            unlock();
            return makeErrorOutcome(AuthResultCode::AUTH_SETUP_REQUIRED, "initial_setup_required");
        }
        const PasswordHashRecord factoryHash = buildFactorySetupCredentialRecord();
        const hal::TimeMs t0 = clock_.millis();
        const bool curOk     = hasher_.verifyPassword(currentPassword, strlen(currentPassword),
                                                      factoryHash);
        lastPbkdf2DurationMs_ = static_cast<uint32_t>(clock_.millis() - t0);
        if (!curOk) {
            audit_.recordEvent(SecurityAuditEventType::AUDIT_PASSWORD_CHANGED, 1UL, "rest", false,
                               "factory_current_password_mismatch");
            unlock();
            return makeErrorOutcome(AuthResultCode::AUTH_INVALID_CREDENTIALS,
                                    "current_password_incorrect");
        }
        const size_t newLen = strlen(newPassword);
        const PasswordPolicyError pe =
            PasswordPolicy::validate(newPassword, newLen, "admin", deviceId_);
        if (pe != PasswordPolicyError::PWD_OK) {
            unlock();
            return makeErrorOutcome(AuthResultCode::AUTH_WEAK_PASSWORD,
                                    passwordPolicyErrorToStr(pe));
        }
        PasswordHashRecord newHash{};
        const hal::TimeMs t1  = clock_.millis();
        const bool hashed     = hasher_.hashPassword(newPassword, newLen, newHash);
        lastPbkdf2DurationMs_ = static_cast<uint32_t>(clock_.millis() - t1);
        if (!hashed) {
            unlock();
            return makeErrorOutcome(AuthResultCode::AUTH_CREDENTIAL_STORAGE_ERROR, "hash_failed");
        }
        uint32_t adminId       = 0UL;
        const UserOpStatus ust = users_.createInitialAdmin(
            "admin", "Administrator", newHash, getBootId(), getCurrentEpochSec(), adminId);
        CryptoRng::secureZero(&newHash, sizeof(newHash));
        if (ust != UserOpStatus::UOP_OK) {
            unlock();
            return makeErrorOutcome(mapUserOpError(ust), "initial_admin_persist_failed");
        }
        // Revoke all temporary factory sessions and mint a full Administrator session!
        (void)sessions_.revokeAllSessions();
        const UserRecord* admin = users_.findById(adminId);
        AuthOutcome out{};
        out.ok                 = true;
        out.code               = AuthResultCode::AUTH_OK;
        out.httpStatus         = 200U;
        out.userId             = adminId;
        out.role               = UserRole::UROLE_ADMINISTRATOR;
        out.mustChangePassword = false;
        out.detail             = "initial_admin_password_configured";
        if (admin != nullptr) {
            strncpy(out.username, admin->username, sizeof(out.username) - 1U);
            const SessionCreateResult scr = sessions_.createSession(*admin, method, clientIp);
            if (scr.ok) {
                strncpy(out.sessionId, scr.sessionId, sizeof(out.sessionId) - 1U);
                strncpy(out.rawTokenHex, scr.rawTokenHex, sizeof(out.rawTokenHex) - 1U);
                strncpy(out.csrfTokenHex, scr.csrfTokenHex, sizeof(out.csrfTokenHex) - 1U);
            }
        }
        audit_.recordEvent(SecurityAuditEventType::AUDIT_INITIAL_ADMIN_SETUP, adminId, "rest", true,
                           "domestic_admin_password_set", true);
        unlock();
        return out;
    }
#endif

    const UserRecord* user = users_.findById(userId);
    if (user == nullptr) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_USER_NOT_FOUND, "user_not_found");
    }

    const hal::TimeMs t0 = clock_.millis();
    const bool curOk =
        hasher_.verifyPassword(currentPassword, strlen(currentPassword), user->passwordHash);
    lastPbkdf2DurationMs_ = static_cast<uint32_t>(clock_.millis() - t0);
    if (!curOk) {
        audit_.recordEvent(SecurityAuditEventType::AUDIT_PASSWORD_CHANGED, userId, "rest", false,
                           "current_password_mismatch");
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_INVALID_CREDENTIALS,
                                "current_password_incorrect");
    }

    const size_t newLen = strlen(newPassword);
    const PasswordPolicyError pe =
        PasswordPolicy::validate(newPassword, newLen, user->username, deviceId_);
    if (pe != PasswordPolicyError::PWD_OK) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_WEAK_PASSWORD, passwordPolicyErrorToStr(pe));
    }

    PasswordHashRecord newHash{};
    const hal::TimeMs t1 = clock_.millis();
    const bool hashed    = hasher_.hashPassword(newPassword, newLen, newHash);
    lastPbkdf2DurationMs_ = static_cast<uint32_t>(clock_.millis() - t1);
    if (!hashed) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_CREDENTIAL_STORAGE_ERROR, "hash_failed");
    }

    const UserOpStatus ust = users_.updatePasswordHash(userId, newHash);
    CryptoRng::secureZero(&newHash, sizeof(newHash));
    if (ust != UserOpStatus::UOP_OK) {
        unlock();
        return makeErrorOutcome(mapUserOpError(ust), "password_persist_failed");
    }

    // Revoke ALL prior sessions for this user and issue a fresh rotated session!
    (void)sessions_.revokeSessionsForUser(userId);
    const UserRecord* updatedUser = users_.findById(userId);
    AuthOutcome out{};
    out.ok         = true;
    out.code       = AuthResultCode::AUTH_OK;
    out.httpStatus = 200U;
    out.userId     = userId;
    out.detail     = "password_changed_sessions_rotated";
    if (updatedUser != nullptr) {
        out.role = updatedUser->role;
        strncpy(out.username, updatedUser->username, sizeof(out.username) - 1U);
        const SessionCreateResult scr =
            sessions_.createSession(*updatedUser, method, clientIp, currentSessionId);
        if (scr.ok) {
            strncpy(out.sessionId, scr.sessionId, sizeof(out.sessionId) - 1U);
            strncpy(out.rawTokenHex, scr.rawTokenHex, sizeof(out.rawTokenHex) - 1U);
            strncpy(out.csrfTokenHex, scr.csrfTokenHex, sizeof(out.csrfTokenHex) - 1U);
        }
    }

    audit_.recordEvent(SecurityAuditEventType::AUDIT_PASSWORD_CHANGED, userId, "rest", true,
                       "self_password_changed", true);
    unlock();
    return out;
}

AuthOutcome AuthenticationManager::createUserAccount(uint32_t actorUserId, const char* username,
                                                     const char* displayName, UserRole role,
                                                     const char* password,
                                                     uint32_t serviceGrantTtlSec) {
    if (!lock()) {
        return makeErrorOutcome(AuthResultCode::AUTH_WORKER_BUSY, "auth_lock_timeout");
    }
    if (username == nullptr || password == nullptr || role == UserRole::UROLE_NONE) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_INVALID_INPUT, "invalid_user_fields");
    }
    const size_t pwLen = strlen(password);
    const PasswordPolicyError pe =
        PasswordPolicy::validate(password, pwLen, username, deviceId_);
    if (pe != PasswordPolicyError::PWD_OK) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_WEAK_PASSWORD, passwordPolicyErrorToStr(pe));
    }

    PasswordHashRecord hashRec{};
    const hal::TimeMs t0  = clock_.millis();
    const bool hashed     = hasher_.hashPassword(password, pwLen, hashRec);
    lastPbkdf2DurationMs_ = static_cast<uint32_t>(clock_.millis() - t0);
    if (!hashed) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_CREDENTIAL_STORAGE_ERROR, "hash_failed");
    }

    uint32_t newId         = 0UL;
    const UserOpStatus ust = users_.createUser(
        username, (displayName != nullptr && displayName[0] != '\0') ? displayName : username, role,
        hashRec, getBootId(), getCurrentEpochSec(), serviceGrantTtlSec, newId);
    CryptoRng::secureZero(&hashRec, sizeof(hashRec));
    if (ust != UserOpStatus::UOP_OK) {
        unlock();
        return makeErrorOutcome(mapUserOpError(ust), "user_create_failed");
    }

    audit_.recordEvent(SecurityAuditEventType::AUDIT_USER_CREATED, actorUserId, "rest", true,
                       userRoleToStr(role), true);
    AuthOutcome out{};
    out.ok         = true;
    out.code       = AuthResultCode::AUTH_OK;
    out.httpStatus = 201U;
    out.userId     = newId;
    out.role       = role;
    strncpy(out.username, username, sizeof(out.username) - 1U);
    out.detail = "user_created";
    unlock();
    return out;
}

AuthOutcome AuthenticationManager::updateUserRole(uint32_t actorUserId, uint32_t targetUserId,
                                                  UserRole newRole) {
    if (!lock()) {
        return makeErrorOutcome(AuthResultCode::AUTH_WORKER_BUSY, "auth_lock_timeout");
    }
    const UserOpStatus ust = users_.changeRole(targetUserId, newRole);
    if (ust != UserOpStatus::UOP_OK) {
        unlock();
        return makeErrorOutcome(mapUserOpError(ust), "role_change_failed");
    }
    // Immediate session revocation on role change (Phase 10 Section 15)
    (void)sessions_.revokeSessionsForUser(targetUserId);
    audit_.recordEvent(SecurityAuditEventType::AUDIT_ROLE_CHANGED, actorUserId, "rest", true,
                       userRoleToStr(newRole), true);
    AuthOutcome out{};
    out.ok         = true;
    out.code       = AuthResultCode::AUTH_OK;
    out.httpStatus = 200U;
    out.userId     = targetUserId;
    out.role       = newRole;
    out.detail     = "role_updated_sessions_revoked";
    unlock();
    return out;
}

AuthOutcome AuthenticationManager::setUserStatus(uint32_t actorUserId, uint32_t targetUserId,
                                                 AccountStatus status) {
    if (!lock()) {
        return makeErrorOutcome(AuthResultCode::AUTH_WORKER_BUSY, "auth_lock_timeout");
    }
    const UserOpStatus ust = users_.setAccountStatus(targetUserId, status);
    if (ust != UserOpStatus::UOP_OK) {
        unlock();
        return makeErrorOutcome(mapUserOpError(ust), "status_update_failed");
    }
    if (status != AccountStatus::ACCT_ACTIVE) {
        (void)sessions_.revokeSessionsForUser(targetUserId);
        audit_.recordEvent(SecurityAuditEventType::AUDIT_SESSION_REVOKED, actorUserId, "rest", true,
                           "account_disabled_revoked", true);
    }
    AuthOutcome out{};
    out.ok         = true;
    out.code       = AuthResultCode::AUTH_OK;
    out.httpStatus = 200U;
    out.userId     = targetUserId;
    out.detail     = accountStatusToStr(status);
    unlock();
    return out;
}

AuthOutcome AuthenticationManager::adminResetUserPassword(uint32_t actorUserId,
                                                          uint32_t targetUserId,
                                                          const char* newPassword) {
    if (!lock()) {
        return makeErrorOutcome(AuthResultCode::AUTH_WORKER_BUSY, "auth_lock_timeout");
    }
    const UserRecord* target = users_.findById(targetUserId);
    if (target == nullptr) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_USER_NOT_FOUND, "user_not_found");
    }
    if (newPassword == nullptr) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_INVALID_INPUT, "missing_password");
    }
    const size_t pwLen = strlen(newPassword);
    const PasswordPolicyError pe =
        PasswordPolicy::validate(newPassword, pwLen, target->username, deviceId_);
    if (pe != PasswordPolicyError::PWD_OK) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_WEAK_PASSWORD, passwordPolicyErrorToStr(pe));
    }

    PasswordHashRecord hashRec{};
    const hal::TimeMs t0  = clock_.millis();
    const bool hashed     = hasher_.hashPassword(newPassword, pwLen, hashRec);
    lastPbkdf2DurationMs_ = static_cast<uint32_t>(clock_.millis() - t0);
    if (!hashed) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_CREDENTIAL_STORAGE_ERROR, "hash_failed");
    }

    const UserOpStatus ust = users_.updatePasswordHash(targetUserId, hashRec);
    CryptoRng::secureZero(&hashRec, sizeof(hashRec));
    if (ust != UserOpStatus::UOP_OK) {
        unlock();
        return makeErrorOutcome(mapUserOpError(ust), "password_reset_failed");
    }

    (void)sessions_.revokeSessionsForUser(targetUserId);
    audit_.recordEvent(SecurityAuditEventType::AUDIT_PASSWORD_CHANGED, actorUserId, "rest", true,
                       "admin_password_reset", true);
    AuthOutcome out{};
    out.ok         = true;
    out.code       = AuthResultCode::AUTH_OK;
    out.httpStatus = 200U;
    out.userId     = targetUserId;
    out.detail     = "password_reset_sessions_revoked";
    unlock();
    return out;
}

AuthOutcome AuthenticationManager::deleteUserAccount(uint32_t actorUserId, uint32_t targetUserId) {
    if (!lock()) {
        return makeErrorOutcome(AuthResultCode::AUTH_WORKER_BUSY, "auth_lock_timeout");
    }
    const UserOpStatus ust = users_.deleteUser(targetUserId);
    if (ust != UserOpStatus::UOP_OK) {
        unlock();
        return makeErrorOutcome(mapUserOpError(ust), "user_delete_failed");
    }
    (void)sessions_.revokeSessionsForUser(targetUserId);
    audit_.recordEvent(SecurityAuditEventType::AUDIT_USER_DELETED, actorUserId, "rest", true,
                       "user_deleted", true);
    AuthOutcome out{};
    out.ok         = true;
    out.code       = AuthResultCode::AUTH_OK;
    out.httpStatus = 200U;
    out.userId     = targetUserId;
    out.detail     = "user_deleted";
    unlock();
    return out;
}

AuthOutcome AuthenticationManager::revokeUserSessions(uint32_t actorUserId, uint32_t targetUserId) {
    if (!lock()) {
        return makeErrorOutcome(AuthResultCode::AUTH_WORKER_BUSY, "auth_lock_timeout");
    }
    if (users_.findById(targetUserId) == nullptr) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_USER_NOT_FOUND, "user_not_found");
    }
    (void)sessions_.revokeSessionsForUser(targetUserId);
    audit_.recordEvent(SecurityAuditEventType::AUDIT_SESSION_REVOKED, actorUserId, "rest", true,
                       "user_sessions_revoked", true);
    AuthOutcome out{};
    out.ok         = true;
    out.code       = AuthResultCode::AUTH_OK;
    out.httpStatus = 200U;
    out.userId     = targetUserId;
    out.detail     = "user_sessions_revoked";
    unlock();
    return out;
}

AuthOutcome AuthenticationManager::revokeSessionById(uint32_t actorUserId, const char* sessionId,
                                                     bool isAdmin) {
    if (!lock()) {
        return makeErrorOutcome(AuthResultCode::AUTH_WORKER_BUSY, "auth_lock_timeout");
    }
    const SessionValidationResult vr = sessions_.validateSessionId(sessionId, false);
    if (!vr.valid) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_USER_NOT_FOUND, "session_not_found");
    }
    if (!isAdmin && vr.session.userId != actorUserId) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_PERMISSION_DENIED, "cannot_revoke_other_user");
    }
    (void)sessions_.revokeSessionById(sessionId);
    audit_.recordEvent(SecurityAuditEventType::AUDIT_SESSION_REVOKED, actorUserId, "rest", true,
                       "single_session_revoked", true);
    AuthOutcome out{};
    out.ok         = true;
    out.code       = AuthResultCode::AUTH_OK;
    out.httpStatus = 200U;
    out.userId     = vr.session.userId;
    out.detail     = "session_revoked";
    unlock();
    return out;
}

size_t AuthenticationManager::revokeAllSessions(uint32_t actorUserId, const char* sourceIf) {
    if (!lock()) {
        return 0U;
    }
    const size_t n = sessions_.revokeAllSessions();
    audit_.recordEvent(SecurityAuditEventType::AUDIT_SESSION_REVOKED, actorUserId,
                       (sourceIf != nullptr) ? sourceIf : "glcd", true, "all_sessions_revoked",
                       true);
    unlock();
    return n;
}

AuthOutcome AuthenticationManager::completePasswordRecovery(const char* physicalChallenge,
                                                            const char* newPassword,
                                                            const char* fallbackUsernameIfCorrupted,
                                                            const char* sourceIf) {
    if (!transport_.areAuthenticatedEndpointsPermitted()) {
        return makeErrorOutcome(AuthResultCode::AUTH_TRANSPORT_SECURITY_REQUIRED,
                                "https_required_for_recovery");
    }
    if (!lock()) {
        return makeErrorOutcome(AuthResultCode::AUTH_WORKER_BUSY, "auth_lock_timeout");
    }
    if (newPassword == nullptr) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_INVALID_INPUT, "missing_password");
    }

    const PhysicalAuthOperation expectedOp =
        users_.isCorrupted() ? PhysicalAuthOperation::PHYS_OP_CORRUPTION_RECOVERY
                             : PhysicalAuthOperation::PHYS_OP_PASSWORD_RECOVERY;
    const PhysicalAuthVerifyStatus pvs =
        physAuth_.consumeAuthorization(expectedOp, physicalChallenge);
    if (pvs != PhysicalAuthVerifyStatus::PVERIFY_OK) {
        audit_.recordEvent(SecurityAuditEventType::AUDIT_PASSWORD_RECOVERY, 0UL,
                           (sourceIf != nullptr) ? sourceIf : "rest", false,
                           "physical_challenge_invalid");
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_PHYSICAL_AUTH_REQUIRED,
                                "valid_physical_challenge_required");
    }

    const size_t pwLen = strlen(newPassword);
    const PasswordPolicyError pe =
        PasswordPolicy::validate(newPassword, pwLen, fallbackUsernameIfCorrupted, deviceId_);
    if (pe != PasswordPolicyError::PWD_OK) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_WEAK_PASSWORD, passwordPolicyErrorToStr(pe));
    }

    PasswordHashRecord newHash{};
    const hal::TimeMs t0  = clock_.millis();
    const bool hashed     = hasher_.hashPassword(newPassword, pwLen, newHash);
    lastPbkdf2DurationMs_ = static_cast<uint32_t>(clock_.millis() - t0);
    if (!hashed) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_CREDENTIAL_STORAGE_ERROR, "hash_failed");
    }

    uint32_t adminId       = 0UL;
    const UserOpStatus ust = users_.resetPrimaryAdminPasswordForRecovery(
        fallbackUsernameIfCorrupted, newHash, getBootId(), getCurrentEpochSec(), adminId);
    CryptoRng::secureZero(&newHash, sizeof(newHash));
    if (ust != UserOpStatus::UOP_OK) {
        unlock();
        return makeErrorOutcome(mapUserOpError(ust), "recovery_persist_failed");
    }

    // Revoke ALL active sessions and clear login throttles while preserving operational data/lockouts!
    (void)sessions_.revokeAllSessions();
    rateLimiter_.reset();
    audit_.recordEvent(SecurityAuditEventType::AUDIT_PASSWORD_RECOVERY, adminId,
                       (sourceIf != nullptr) ? sourceIf : "rest", true,
                       "admin_password_recovered", true);

    AuthOutcome out{};
    out.ok         = true;
    out.code       = AuthResultCode::AUTH_OK;
    out.httpStatus = 200U;
    out.userId     = adminId;
    out.role       = UserRole::UROLE_ADMINISTRATOR;
    out.detail     = "password_recovered_sessions_revoked";
    unlock();
    return out;
}

AuthOutcome AuthenticationManager::transferOwnership(const char* physicalChallenge,
                                                     const char* newAdminUsername,
                                                     const char* newDisplayName,
                                                     const char* newPassword,
                                                     const char* sourceIf) {
    if (!transport_.areAuthenticatedEndpointsPermitted()) {
        return makeErrorOutcome(AuthResultCode::AUTH_TRANSPORT_SECURITY_REQUIRED,
                                "https_required_for_transfer");
    }
    if (!lock()) {
        return makeErrorOutcome(AuthResultCode::AUTH_WORKER_BUSY, "auth_lock_timeout");
    }
    if (newAdminUsername == nullptr || newPassword == nullptr ||
        !PasswordPolicy::validateUsername(newAdminUsername)) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_INVALID_INPUT, "invalid_username");
    }

    const PhysicalAuthVerifyStatus pvs = physAuth_.consumeAuthorization(
        PhysicalAuthOperation::PHYS_OP_OWNERSHIP_TRANSFER, physicalChallenge);
    if (pvs != PhysicalAuthVerifyStatus::PVERIFY_OK) {
        audit_.recordEvent(SecurityAuditEventType::AUDIT_OWNERSHIP_TRANSFER, 0UL,
                           (sourceIf != nullptr) ? sourceIf : "rest", false,
                           "physical_challenge_invalid");
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_PHYSICAL_AUTH_REQUIRED,
                                "valid_physical_challenge_required");
    }

    const size_t pwLen = strlen(newPassword);
    const PasswordPolicyError pe =
        PasswordPolicy::validate(newPassword, pwLen, newAdminUsername, deviceId_);
    if (pe != PasswordPolicyError::PWD_OK) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_WEAK_PASSWORD, passwordPolicyErrorToStr(pe));
    }

    PasswordHashRecord newHash{};
    const hal::TimeMs t0  = clock_.millis();
    const bool hashed     = hasher_.hashPassword(newPassword, pwLen, newHash);
    lastPbkdf2DurationMs_ = static_cast<uint32_t>(clock_.millis() - t0);
    if (!hashed) {
        unlock();
        return makeErrorOutcome(AuthResultCode::AUTH_CREDENTIAL_STORAGE_ERROR, "hash_failed");
    }

    // Revoke every active session & delete non-admin accounts before resetting primary admin
    (void)sessions_.revokeAllSessions();
    for (size_t i = 0U; i < app_config::AUTH_MAX_USERS; ++i) {
        const UserRecord* u = users_.getAtSlot(i);
        if (u != nullptr && u->role != UserRole::UROLE_ADMINISTRATOR) {
            (void)users_.deleteUser(u->userId);
        }
    }
    // Remove secondary admins so only the new owner remains
    uint32_t keepAdminId = 0UL;
    for (size_t i = 0U; i < app_config::AUTH_MAX_USERS; ++i) {
        const UserRecord* u = users_.getAtSlot(i);
        if (u != nullptr && u->role == UserRole::UROLE_ADMINISTRATOR) {
            if (keepAdminId == 0UL) {
                keepAdminId = u->userId;
            } else {
                (void)users_.deleteUser(u->userId);
            }
        }
    }

    uint32_t ownerId = 0UL;
    UserOpStatus ust = UserOpStatus::UOP_STORAGE_ERROR;
    if (keepAdminId == 0UL) {
        ust = users_.resetPrimaryAdminPasswordForRecovery(newAdminUsername, newHash, getBootId(),
                                                          getCurrentEpochSec(), ownerId);
    } else {
        ust     = users_.updateUsername(keepAdminId, newAdminUsername);
        ownerId = keepAdminId;
        if (ust == UserOpStatus::UOP_OK) {
            ust = users_.updatePasswordHash(keepAdminId, newHash);
        }
        if (ust == UserOpStatus::UOP_OK && newDisplayName != nullptr && newDisplayName[0] != '\0') {
            (void)users_.updateDisplayName(keepAdminId, newDisplayName);
        }
    }
    CryptoRng::secureZero(&newHash, sizeof(newHash));
    if (ust != UserOpStatus::UOP_OK) {
        unlock();
        return makeErrorOutcome(mapUserOpError(ust), "ownership_transfer_failed");
    }

    if (ownershipCleanupCb_ != nullptr) {
        ownershipCleanupCb_(ownershipCleanupCtx_);
    }

    rateLimiter_.reset();
    audit_.recordEvent(SecurityAuditEventType::AUDIT_OWNERSHIP_TRANSFER, ownerId,
                       (sourceIf != nullptr) ? sourceIf : "rest", true, "ownership_transferred",
                       true);
    AuthOutcome out{};
    out.ok         = true;
    out.code       = AuthResultCode::AUTH_OK;
    out.httpStatus = 200U;
    out.userId     = ownerId;
    out.role       = UserRole::UROLE_ADMINISTRATOR;
    out.detail     = "ownership_transferred";
    strncpy(out.username, newAdminUsername, sizeof(out.username) - 1U);
    unlock();
    return out;
}

uint32_t AuthenticationManager::enqueueAsyncLogin(const char* username, const char* password,
                                                  SessionAuthMethod method, const char* clientIp) {
    if (username == nullptr || password == nullptr || !lock()) {
        return 0UL;
    }
    for (size_t i = 0U; i < app_config::AUTH_WORKER_QUEUE_DEPTH; ++i) {
        if (workQueue_[i].state == AuthWorkState::WSTATE_EMPTY) {
            AuthWorkItem& w = workQueue_[i];
            memset(&w, 0, sizeof(w));
            w.jobId  = nextJobId_++;
            w.type   = AuthWorkType::WORK_LOGIN;
            w.state  = AuthWorkState::WSTATE_PENDING;
            w.method = method;
            strncpy(w.username, username, sizeof(w.username) - 1U);
            strncpy(w.password, password, sizeof(w.password) - 1U);
            if (clientIp != nullptr) {
                strncpy(w.clientIp, clientIp, sizeof(w.clientIp) - 1U);
            }
            const uint32_t id = w.jobId;
            unlock();
            return id;
        }
    }
    unlock();
    return 0UL;
}

bool AuthenticationManager::processWorkerStep() {
    if (!lock()) {
        return false;
    }
    // Single-concurrency guarantee: execute at most ONE PBKDF2 job at a time on Core 0!
    int pendingIdx = -1;
    for (size_t i = 0U; i < app_config::AUTH_WORKER_QUEUE_DEPTH; ++i) {
        if (workQueue_[i].state == AuthWorkState::WSTATE_PENDING) {
            pendingIdx = static_cast<int>(i);
            break;
        }
    }
    if (pendingIdx < 0) {
        tick();
        unlock();
        return false;
    }

    AuthWorkItem& w = workQueue_[pendingIdx];
    w.state         = AuthWorkState::WSTATE_RUNNING;
    workerBusy_     = true;

    AuthOutcome res{};
    if (w.type == AuthWorkType::WORK_LOGIN) {
        res = authenticateCredentials(w.username, w.password, w.method, w.clientIp);
    }
    // Zero plaintext password immediately after hashing/verification!
    CryptoRng::secureZero(w.password, sizeof(w.password));
    CryptoRng::secureZero(w.newPassword, sizeof(w.newPassword));
    w.outcome   = res;
    w.state     = AuthWorkState::WSTATE_DONE;
    workerBusy_ = false;
    unlock();
    return true;
}

bool AuthenticationManager::popCompletedWork(uint32_t jobId, AuthOutcome& outOutcome) {
    if (jobId == 0UL || !lock()) {
        return false;
    }
    for (size_t i = 0U; i < app_config::AUTH_WORKER_QUEUE_DEPTH; ++i) {
        if (workQueue_[i].jobId == jobId && workQueue_[i].state == AuthWorkState::WSTATE_DONE) {
            outOutcome = workQueue_[i].outcome;
            CryptoRng::secureZero(&workQueue_[i], sizeof(workQueue_[i]));
            workQueue_[i].state = AuthWorkState::WSTATE_EMPTY;
            unlock();
            return true;
        }
    }
    unlock();
    return false;
}

uint8_t AuthenticationManager::getWorkerQueueDepth() const {
    uint8_t n = 0U;
    for (size_t i = 0U; i < app_config::AUTH_WORKER_QUEUE_DEPTH; ++i) {
        if (workQueue_[i].state == AuthWorkState::WSTATE_PENDING ||
            workQueue_[i].state == AuthWorkState::WSTATE_RUNNING) {
            ++n;
        }
    }
    return n;
}

void AuthenticationManager::tick() {
    if (!lock(10U)) {
        return;
    }
    physAuth_.tick();
    users_.refreshAccountExpirations(getCurrentEpochSec());
    sessions_.purgeExpired();
    unlock();
}

SessionValidationResult AuthenticationManager::validateBearerToken(const char* tokenHex,
                                                                   bool extendIdle) {
    SessionValidationResult vr{};
    if (!lock()) {
        vr.status = SessionStatus::SESS_REVOKED;
        return vr;
    }
    users_.refreshAccountExpirations(getCurrentEpochSec());
    vr = sessions_.validateToken(tokenHex, SessionAuthMethod::SESS_BEARER_API, extendIdle);
    unlock();
    return vr;
}

SessionValidationResult AuthenticationManager::validateCookieToken(const char* tokenHex,
                                                                   bool extendIdle) {
    SessionValidationResult vr{};
    if (!lock()) {
        vr.status = SessionStatus::SESS_REVOKED;
        return vr;
    }
    users_.refreshAccountExpirations(getCurrentEpochSec());
    vr = sessions_.validateToken(tokenHex, SessionAuthMethod::SESS_COOKIE_BROWSER, extendIdle);
    unlock();
    return vr;
}

SessionValidationResult AuthenticationManager::revalidateSessionId(const char* sessionId,
                                                                   bool extendIdle) {
    SessionValidationResult vr{};
    if (!lock(10U)) {
        vr.status = SessionStatus::SESS_REVOKED;
        return vr;
    }
    users_.refreshAccountExpirations(getCurrentEpochSec());
    vr = sessions_.validateSessionId(sessionId, extendIdle);
    unlock();
    return vr;
}

bool AuthenticationManager::issueWsTicket(const char* sessionId, char* outTicketHex,
                                          size_t maxLen) {
    if (!lock()) {
        return false;
    }
    const bool ok = sessions_.issueSingleUseWsTicket(sessionId, outTicketHex, maxLen);
    unlock();
    return ok;
}

SessionValidationResult AuthenticationManager::consumeWsTicket(const char* ticketHex) {
    SessionValidationResult vr{};
    if (!lock()) {
        vr.status = SessionStatus::SESS_REVOKED;
        return vr;
    }
    vr = sessions_.consumeWsTicket(ticketHex);
    unlock();
    return vr;
}

SecurityTelemetrySnapshot AuthenticationManager::getTelemetrySnapshot() const {
    SecurityTelemetrySnapshot snap{};
    snap.initialSetupCompleted           = users_.isInitialSetupCompleted();
    snap.singleAdminMode                 = (ENABLE_SINGLE_ADMIN_MODE != 0);
    snap.factoryDefaultActive            = (ENABLE_SINGLE_ADMIN_MODE != 0) &&
                                           !users_.isInitialSetupCompleted() &&
                                           !users_.isCorrupted();
    snap.credentialStoreCorrupted        = users_.isCorrupted();
    snap.nvsEncryptionActive             = CredentialStore::isNvsEncryptionActive();
    const TransportSecurityStatus tst    = transport_.getStatus();
    snap.transportMode                   = tst.mode;
    snap.authenticatedEndpointsPermitted = tst.authenticatedEndpointsPermitted;
    snap.totalUsers                      = static_cast<uint8_t>(users_.getUserCount());
    snap.activeAdmins                    = static_cast<uint8_t>(users_.getActiveAdminCount());
    snap.activeSessions                  = static_cast<uint8_t>(sessions_.getActiveSessionCount());

    uint8_t svcGrants = 0U;
    for (size_t i = 0U; i < app_config::AUTH_MAX_USERS; ++i) {
        const UserRecord* u = users_.getAtSlot(i);
        if (u != nullptr && u->role == UserRole::UROLE_SERVICE_TECHNICIAN &&
            u->status == AccountStatus::ACCT_ACTIVE) {
            ++svcGrants;
        }
    }
    snap.activeServiceGrants      = svcGrants;
    snap.failedLoginCount         = rateLimiter_.getTotalFailures();
    snap.rateLimitedCount         = rateLimiter_.getTotalBlocked();
    snap.loginThrottleActive      = rateLimiter_.isAnyThrottleActive();
    snap.physicalAuthActive       = physAuth_.isActive();
    snap.physicalAuthOp           = physAuth_.getActiveOperation();
    snap.physicalAuthRemainingSec = physAuth_.getRemainingSec();
    snap.auditEventCount          = audit_.getTotalRecorded();
    snap.workerQueueDepth         = getWorkerQueueDepth();
    snap.workerBusy               = workerBusy_;
    snap.lastPbkdf2DurationMs     = lastPbkdf2DurationMs_;
    snap.pbkdf2Iterations         = hasher_.getDefaultIterations();
    return snap;
}

security::AuthRole AuthenticationManager::mapUserRoleToSecurityRole(UserRole r) {
    switch (r) {
        case UserRole::UROLE_VIEWER:
            return security::AuthRole::ROLE_VIEWER;
        case UserRole::UROLE_OPERATOR:
            return security::AuthRole::ROLE_OPERATOR;
        case UserRole::UROLE_ADMINISTRATOR:
            return security::AuthRole::ROLE_ADMINISTRATOR;
        case UserRole::UROLE_SERVICE_TECHNICIAN:
            return security::AuthRole::ROLE_SERVICE;
        case UserRole::UROLE_NONE:
        default:
            return security::AuthRole::ROLE_NONE;
    }
}

UserRole AuthenticationManager::mapSecurityRoleToUserRole(security::AuthRole r) {
    switch (r) {
        case security::AuthRole::ROLE_VIEWER:
            return UserRole::UROLE_VIEWER;
        case security::AuthRole::ROLE_OPERATOR:
            return UserRole::UROLE_OPERATOR;
        case security::AuthRole::ROLE_ADMINISTRATOR:
            return UserRole::UROLE_ADMINISTRATOR;
        case security::AuthRole::ROLE_SERVICE:
            return UserRole::UROLE_SERVICE_TECHNICIAN;
        default:
            return UserRole::UROLE_NONE;
    }
}

// ============================================================================
// LocalAuthProvider (Phase 10 production IAuthProvider)
// ============================================================================
LocalAuthProvider::LocalAuthProvider(AuthenticationManager& authManager)
    : authMgr_(authManager) {}

bool LocalAuthProvider::extractCookieValue(const char* cookieHeader, const char* name, char* outVal,
                                           size_t maxLen) {
    if (cookieHeader == nullptr || name == nullptr || outVal == nullptr || maxLen < 2U) {
        return false;
    }
    const size_t nameLen = strlen(name);
    const char* p        = cookieHeader;
    while (*p != '\0') {
        while (*p == ' ' || *p == ';' || *p == '\t') {
            ++p;
        }
        if (strncmp(p, name, nameLen) == 0 && p[nameLen] == '=') {
            const char* v = p + nameLen + 1U;
            size_t i      = 0U;
            while (v[i] != '\0' && v[i] != ';' && v[i] != '\r' && v[i] != '\n' && i + 1U < maxLen) {
                outVal[i] = v[i];
                ++i;
            }
            outVal[i] = '\0';
            return (i > 0U);
        }
        while (*p != '\0' && *p != ';') {
            ++p;
        }
    }
    return false;
}

security::AuthContext LocalAuthProvider::authenticate(const security::RequestIdentity& id) const {
    security::AuthContext ctx = security::AuthContext::unauthenticated(id.clientIp, id.requestId);

    // Fail closed if transport security forbids authenticated endpoints!
    if (!authMgr_.getTransportSecurity().areAuthenticatedEndpointsPermitted()) {
        return ctx;
    }

    SessionValidationResult vr{};
    bool usedCookie = false;

    // 1. Single-use WebSocket ticket (for WS upgrades)
    if (id.wsTicket[0] != '\0') {
        vr = authMgr_.consumeWsTicket(id.wsTicket);
    }
    // 2. Authorization: Bearer <token> (for API clients — immune to cookie CSRF)
    else if (strncmp(id.authHeader, "Bearer ", 7U) == 0) {
        vr = authMgr_.validateBearerToken(id.authHeader + 7U, true);
    }
    // 3. HttpOnly session cookie: Cookie: tv_session=<token> (for browser dashboard)
    else if (id.cookieHeader[0] != '\0') {
        char cookieToken[app_config::AUTH_TOKEN_BYTES * 2U + 4U] = {0};
        if (extractCookieValue(id.cookieHeader, "tv_session", cookieToken, sizeof(cookieToken))) {
            vr         = authMgr_.validateCookieToken(cookieToken, true);
            usedCookie = true;
            CryptoRng::secureZero(cookieToken, sizeof(cookieToken));
        }
    }

    if (!vr.valid) {
        return ctx;
    }

    ctx.authenticated      = true;
    ctx.role               = AuthenticationManager::mapUserRoleToSecurityRole(vr.session.role);
    ctx.isMockAuth         = false;
    ctx.userId             = vr.session.userId;
    ctx.credentialRevision = vr.session.credentialRevision;
    ctx.cookieAuth         = usedCookie;
    ctx.mustChangePassword = vr.session.mustChangePassword;
    strncpy(ctx.sessionId, vr.session.sessionId, sizeof(ctx.sessionId) - 1U);

    const UserRecord* u = authMgr_.getUserManager().findById(vr.session.userId);
    if (u != nullptr) {
        strncpy(ctx.principalId, u->username, sizeof(ctx.principalId) - 1U);
    } else if (vr.session.mustChangePassword) {
        strncpy(ctx.principalId, "admin", sizeof(ctx.principalId) - 1U);
    }

    // Cookie-authenticated browser mutations MUST pass session-bound CSRF + Origin verification!
    if (usedCookie) {
        const CsrfValidationResult cr = CsrfProtection::validateCookieMutation(
            authMgr_.getSessionManager(), vr.session.sessionId, id.csrfToken, id.origin,
            authMgr_.getAllowedOriginHost());
        ctx.csrfVerified = cr.valid;
    } else {
        // Bearer token auth is not ambient browser state (immune to cookie CSRF)
        ctx.csrfVerified = true;
    }

    return ctx;
}

}  // namespace auth
}  // namespace tankview
