#include <stdio.h>
#include <string.h>
#include <unity.h>

#include "ApiRouter.h"
#include "AuthenticationManager.h"
#include "CommandGateway.h"
#include "MockBoardHal.h"
#include "MockKeyValueStore.h"
#include "RateLimiter.h"
#include "SecurityMiddleware.h"
#include "TimeService.h"

using namespace tankview::api;
using namespace tankview::auth;
using namespace tankview::commands;
using namespace tankview::hal;
using namespace tankview::ratelimit;
using namespace tankview::security;
using namespace tankview::storage;
using namespace tankview::timesvc;

namespace {

void test_session_expiry_monotonic_and_password_rotation() {
    MockClock clock;
    clock.setMillis(10000UL);
    MockKeyValueStore kv;
    kv.init();
    TimeService timeSvc(clock, &kv);
    timeSvc.init();

    CredentialStore store(kv);
    PasswordHasher hasher(50UL, true);
    UserManager users(store, clock);
    SessionManager sessions(clock, users);
    sessions.setTimeouts(60UL, 300UL);  // 60 s idle, 300 s absolute for deterministic test
    LoginRateLimiter loginRl(clock);
    PhysicalAuthorizationService phys(clock);
    SecurityAuditService audit(clock, &timeSvc);
    TransportSecurityManager trans(&kv, true);
    AuthenticationManager authMgr(clock, hasher, users, sessions, loginRl, phys, audit, trans,
                                  &timeSvc);
    authMgr.init("TV-SESS01");
    authMgr.setRequirePhysicalAuthForSetup(false);

    AuthOutcome setup = authMgr.completeInitialSetup("admin", "Admin",
                                                     "Super-Strong-Passphrase-2026!", nullptr,
                                                     "192.168.1.10", SessionAuthMethod::SESS_BEARER_API);
    TEST_ASSERT_TRUE(setup.ok);

    // Two concurrent sessions for same admin
    AuthOutcome s1 = authMgr.authenticateCredentials("admin", "Super-Strong-Passphrase-2026!",
                                                     SessionAuthMethod::SESS_BEARER_API,
                                                     "192.168.1.11");
    AuthOutcome s2 = authMgr.authenticateCredentials("admin", "Super-Strong-Passphrase-2026!",
                                                     SessionAuthMethod::SESS_COOKIE_BROWSER,
                                                     "192.168.1.12");
    TEST_ASSERT_TRUE(s1.ok);
    TEST_ASSERT_TRUE(s2.ok);

    // Cookie token CANNOT be accepted as Bearer and Bearer CANNOT be accepted as Cookie!
    TEST_ASSERT_FALSE(authMgr.validateBearerToken(s2.rawTokenHex, false).valid);
    TEST_ASSERT_FALSE(authMgr.validateCookieToken(s1.rawTokenHex, false).valid);
    TEST_ASSERT_TRUE(authMgr.validateBearerToken(s1.rawTokenHex, false).valid);

    // Wall-clock NTP jump forward by 10 years MUST NOT expire monotonic session!
    timeSvc.setWallClockEpoch(2000000000ULL, TimeSource::NTP_FUTURE);
    TEST_ASSERT_TRUE(authMgr.validateBearerToken(s1.rawTokenHex, false).valid);

    // Password change revokes ALL prior sessions and rotates current session!
    AuthOutcome chg = authMgr.changeOwnPassword(s1.userId, s1.sessionId,
                                                "Super-Strong-Passphrase-2026!",
                                                "Brand-New-Strong-Passphrase-2026!",
                                                "192.168.1.11", SessionAuthMethod::SESS_BEARER_API);
    TEST_ASSERT_TRUE(chg.ok);
    TEST_ASSERT_FALSE(authMgr.validateBearerToken(s1.rawTokenHex, false).valid);
    TEST_ASSERT_FALSE(authMgr.validateCookieToken(s2.rawTokenHex, false).valid);
    TEST_ASSERT_TRUE(authMgr.validateBearerToken(chg.rawTokenHex, false).valid);

    // Monotonic idle timeout (61 s without activity -> expired!)
    clock.advanceMs(61000UL);
    SessionValidationResult expired = authMgr.validateBearerToken(chg.rawTokenHex, false);
    TEST_ASSERT_FALSE(expired.valid);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SessionStatus::SESS_EXPIRED_IDLE),
                          static_cast<int>(expired.status));

    // Monotonic absolute timeout (even with continuous activity, expires at 300 s!)
    AuthOutcome s3 = authMgr.authenticateCredentials("admin", "Brand-New-Strong-Passphrase-2026!",
                                                     SessionAuthMethod::SESS_BEARER_API,
                                                     "192.168.1.11");
    TEST_ASSERT_TRUE(s3.ok);
    for (int i = 0; i < 6; ++i) {
        clock.advanceMs(50000UL);
        (void)authMgr.validateBearerToken(s3.rawTokenHex, true);
    }
    clock.advanceMs(5000UL);
    SessionValidationResult absExp = authMgr.validateBearerToken(s3.rawTokenHex, true);
    TEST_ASSERT_FALSE(absExp.valid);
}

void test_csrf_protection_and_origin_validation() {
    MockClock clock;
    clock.setMillis(1000UL);
    MockKeyValueStore kv;
    kv.init();
    CredentialStore store(kv);
    PasswordHasher hasher(50UL, true);
    UserManager users(store, clock);
    SessionManager sessions(clock, users);
    LoginRateLimiter loginRl(clock);
    PhysicalAuthorizationService phys(clock);
    SecurityAuditService audit(clock);
    TransportSecurityManager trans(&kv, true);
    AuthenticationManager authMgr(clock, hasher, users, sessions, loginRl, phys, audit, trans);
    authMgr.init("TV-CSRF01");
    authMgr.setRequirePhysicalAuthForSetup(false);
    authMgr.setAllowedOriginHost("tankview-csrf.local");

    AuthOutcome setup = authMgr.completeInitialSetup("admin", "Admin",
                                                     "Csrf-Protected-Passphrase-2026!", nullptr,
                                                     "192.168.1.20",
                                                     SessionAuthMethod::SESS_COOKIE_BROWSER);
    TEST_ASSERT_TRUE(setup.ok);

    LocalAuthProvider provider(authMgr);
    SecurityMiddleware sec(provider, clock);
    sec.setAllowedOriginHost("tankview-csrf.local");
    RateLimiter apiRl(clock);
    CommandGateway gw(clock);
    gw.init();

    ApiServiceDeps deps{};
    deps.clock          = &clock;
    deps.commandGateway = &gw;
    deps.security       = &sec;
    deps.rateLimiter    = &apiRl;
    deps.authManager    = &authMgr;
    ApiRouter router(deps);

    char buf[1024];
    auto callStop = [&](const char* cookieTok, const char* csrfTok, const char* origin) {
        ApiRequest req{};
        req.method = HttpMethod::HTTP_M_POST;
        strncpy(req.uri, "/api/v1/pump/stop", sizeof(req.uri) - 1U);
        strncpy(req.path, "/api/v1/pump/stop", sizeof(req.path) - 1U);
        strncpy(req.contentType, "application/json", sizeof(req.contentType) - 1U);
        strncpy(req.identity.clientIp, "192.168.1.20", sizeof(req.identity.clientIp) - 1U);
        snprintf(req.identity.cookieHeader, sizeof(req.identity.cookieHeader), "tv_session=%s",
                 cookieTok);
        if (csrfTok != nullptr) {
            strncpy(req.identity.csrfToken, csrfTok, sizeof(req.identity.csrfToken) - 1U);
        }
        if (origin != nullptr) {
            strncpy(req.identity.origin, origin, sizeof(req.identity.origin) - 1U);
        }
        req.body    = "{\"reason\":\"csrf_test\"}";
        req.bodyLen = strlen(req.body);

        ApiResponse resp{};
        resp.bodyBuf = buf;
        resp.bodyCap = sizeof(buf);
        router.handleRequest(req, resp);
        return resp.httpStatus;
    };

    // 1. Missing CSRF token on cookie mutation -> 403
    TEST_ASSERT_EQUAL_UINT16(403U, callStop(setup.rawTokenHex, "", "http://tankview-csrf.local"));
    // 2. Wrong CSRF token -> 403
    TEST_ASSERT_EQUAL_UINT16(403U, callStop(setup.rawTokenHex, "deadbeef", "http://tankview-csrf.local"));
    // 3. Untrusted cross-site Origin even with right CSRF token -> 403
    TEST_ASSERT_EQUAL_UINT16(403U, callStop(setup.rawTokenHex, setup.csrfTokenHex, "https://evil.example"));
    // 4. Valid session cookie + valid CSRF token + trusted local Origin -> 202 Accepted!
    TEST_ASSERT_EQUAL_UINT16(202U, callStop(setup.rawTokenHex, setup.csrfTokenHex, "http://tankview-csrf.local"));
}

void test_login_rate_limiting_bounded_memory_and_no_enumeration() {
    MockClock clock;
    clock.setMillis(1000UL);
    MockKeyValueStore kv;
    kv.init();
    CredentialStore store(kv);
    PasswordHasher hasher(40UL, true);
    UserManager users(store, clock);
    SessionManager sessions(clock, users);
    LoginRateLimiter loginRl(clock);
    PhysicalAuthorizationService phys(clock);
    SecurityAuditService audit(clock);
    TransportSecurityManager trans(&kv, true);
    AuthenticationManager authMgr(clock, hasher, users, sessions, loginRl, phys, audit, trans);
    authMgr.init("TV-RL01");
    authMgr.setRequirePhysicalAuthForSetup(false);
    TEST_ASSERT_TRUE(authMgr.completeInitialSetup("admin", "Admin",
                                                  "Rate-Limited-Passphrase-2026!!", nullptr,
                                                  "192.168.1.30",
                                                  SessionAuthMethod::SESS_BEARER_API)
                         .ok);

    // Unknown user vs wrong password produce IDENTICAL error code & HTTP status (no enumeration!)
    AuthOutcome badUser = authMgr.authenticateCredentials("nonexistent", "Wrong-Pass-123456!",
                                                          SessionAuthMethod::SESS_BEARER_API,
                                                          "192.168.1.31");
    AuthOutcome badPass = authMgr.authenticateCredentials("admin", "Wrong-Pass-123456!",
                                                          SessionAuthMethod::SESS_BEARER_API,
                                                          "192.168.1.32");
    TEST_ASSERT_EQUAL_INT(static_cast<int>(AuthResultCode::AUTH_INVALID_CREDENTIALS),
                          static_cast<int>(badUser.code));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(AuthResultCode::AUTH_INVALID_CREDENTIALS),
                          static_cast<int>(badPass.code));
    TEST_ASSERT_EQUAL_UINT16(401U, badUser.httpStatus);
    TEST_ASSERT_EQUAL_UINT16(401U, badPass.httpStatus);

    // Repeated failures trigger progressive cooldown (429 + Retry-After)
    for (int i = 0; i < 4; ++i) {
        (void)authMgr.authenticateCredentials("admin", "Wrong-Pass-123456!",
                                              SessionAuthMethod::SESS_BEARER_API, "192.168.1.32");
    }
    AuthOutcome throttled = authMgr.authenticateCredentials("admin", "Rate-Limited-Passphrase-2026!!",
                                                            SessionAuthMethod::SESS_BEARER_API,
                                                            "192.168.1.32");
    TEST_ASSERT_EQUAL_INT(static_cast<int>(AuthResultCode::AUTH_RATE_LIMITED),
                          static_cast<int>(throttled.code));
    TEST_ASSERT_EQUAL_UINT16(429U, throttled.httpStatus);
    TEST_ASSERT_GREATER_THAN_UINT32(0UL, throttled.retryAfterSec);

    // Cooldown expires -> valid login succeeds (NO permanent remote account lockout!)
    clock.advanceMs((throttled.retryAfterSec + 2UL) * 1000UL);
    AuthOutcome okAfterWait = authMgr.authenticateCredentials("admin", "Rate-Limited-Passphrase-2026!!",
                                                              SessionAuthMethod::SESS_BEARER_API,
                                                              "192.168.1.32");
    TEST_ASSERT_TRUE(okAfterWait.ok);

    // Flood with 50 distinct usernames/IPs -> LRU slots stay strictly bounded <= 8!
    for (int i = 0; i < 50; ++i) {
        char u[20], ip[24];
        snprintf(u, sizeof(u), "flood%d", i);
        snprintf(ip, sizeof(ip), "10.0.0.%d", i + 1);
        loginRl.recordFailure(u, ip);
    }
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(tankview::app_config::AUTH_LOGIN_RL_SLOTS,
                                     static_cast<uint32_t>(loginRl.getActiveAccountSlots()));
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(tankview::app_config::AUTH_LOGIN_RL_SLOTS,
                                     static_cast<uint32_t>(loginRl.getActiveClientSlots()));
}

}  // namespace

void setUp() {}
void tearDown() {}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_session_expiry_monotonic_and_password_rotation);
    RUN_TEST(test_csrf_protection_and_origin_validation);
    RUN_TEST(test_login_rate_limiting_bounded_memory_and_no_enumeration);
    return UNITY_END();
}
