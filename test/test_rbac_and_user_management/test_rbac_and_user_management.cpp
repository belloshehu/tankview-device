#include <stdio.h>
#include <string.h>
#include <unity.h>

#include "ApiRouter.h"
#include "AuthenticationManager.h"
#include "CommandGateway.h"
#include "DeviceIdentity.h"
#include "JsonCodec.h"
#include "MockBoardHal.h"
#include "MockKeyValueStore.h"
#include "RateLimiter.h"
#include "SecurityMiddleware.h"

using namespace tankview::api;
using namespace tankview::auth;
using namespace tankview::commands;
using namespace tankview::hal;
using namespace tankview::identity;
using namespace tankview::ratelimit;
using namespace tankview::security;
using namespace tankview::storage;

namespace {

ApiRequest makeApiReq(HttpMethod method, const char* path, const char* body = nullptr,
                      const char* bearerToken = nullptr) {
    ApiRequest r{};
    r.method = method;
    strncpy(r.uri, path, sizeof(r.uri) - 1U);
    strncpy(r.path, path, sizeof(r.path) - 1U);
    strncpy(r.contentType, "application/json", sizeof(r.contentType) - 1U);
    strncpy(r.identity.clientIp, "192.168.1.50", sizeof(r.identity.clientIp) - 1U);
    strncpy(r.identity.requestId, "req-rbac", sizeof(r.identity.requestId) - 1U);
    if (bearerToken != nullptr && bearerToken[0] != '\0') {
        snprintf(r.identity.authHeader, sizeof(r.identity.authHeader), "Bearer %s", bearerToken);
    }
    if (body != nullptr) {
        r.body    = body;
        r.bodyLen = strlen(body);
    }
    return r;
}

void test_complete_rbac_permission_matrix() {
    // NONE gets zero permissions (default-deny)
    TEST_ASSERT_EQUAL_UINT32(0UL, AuthorizationManager::getPermissionMask(UserRole::UROLE_NONE));

    // VIEWER: read-only operational/history/predictions, NO pump control, NO network/diag/user/audit
    TEST_ASSERT_TRUE(AuthorizationManager::hasPermission(UserRole::UROLE_VIEWER, Permission::PERM_PUMP_READ));
    TEST_ASSERT_TRUE(AuthorizationManager::hasPermission(UserRole::UROLE_VIEWER, Permission::PERM_HISTORY_READ));
    TEST_ASSERT_FALSE(AuthorizationManager::hasPermission(UserRole::UROLE_VIEWER, Permission::PERM_PUMP_START));
    TEST_ASSERT_FALSE(AuthorizationManager::hasPermission(UserRole::UROLE_VIEWER, Permission::PERM_PUMP_STOP));
    TEST_ASSERT_FALSE(AuthorizationManager::hasPermission(UserRole::UROLE_VIEWER, Permission::PERM_NETWORK_READ));
    TEST_ASSERT_FALSE(AuthorizationManager::hasPermission(UserRole::UROLE_VIEWER, Permission::PERM_SYSTEM_DIAGNOSTICS));
    TEST_ASSERT_FALSE(AuthorizationManager::hasPermission(UserRole::UROLE_VIEWER, Permission::PERM_USER_MANAGE));

    // OPERATOR: pump control + fault ack, NO sensor/pump/network config, NO fault reset, NO users
    TEST_ASSERT_TRUE(AuthorizationManager::hasPermission(UserRole::UROLE_OPERATOR, Permission::PERM_PUMP_START));
    TEST_ASSERT_TRUE(AuthorizationManager::hasPermission(UserRole::UROLE_OPERATOR, Permission::PERM_PUMP_STOP));
    TEST_ASSERT_TRUE(AuthorizationManager::hasPermission(UserRole::UROLE_OPERATOR, Permission::PERM_PUMP_MODE_CHANGE));
    TEST_ASSERT_TRUE(AuthorizationManager::hasPermission(UserRole::UROLE_OPERATOR, Permission::PERM_FAULT_ACKNOWLEDGE));
    TEST_ASSERT_FALSE(AuthorizationManager::hasPermission(UserRole::UROLE_OPERATOR, Permission::PERM_FAULT_RESET_REQUEST));
    TEST_ASSERT_FALSE(AuthorizationManager::hasPermission(UserRole::UROLE_OPERATOR, Permission::PERM_SENSOR_CONFIGURE));
    TEST_ASSERT_FALSE(AuthorizationManager::hasPermission(UserRole::UROLE_OPERATOR, Permission::PERM_USER_MANAGE));

    // SERVICE_TECHNICIAN: calibration + fault reset + diagnostics + network read, NO pump start, NO user manage
    TEST_ASSERT_TRUE(AuthorizationManager::hasPermission(UserRole::UROLE_SERVICE_TECHNICIAN, Permission::PERM_SENSOR_CALIBRATE));
    TEST_ASSERT_TRUE(AuthorizationManager::hasPermission(UserRole::UROLE_SERVICE_TECHNICIAN, Permission::PERM_FAULT_RESET_REQUEST));
    TEST_ASSERT_TRUE(AuthorizationManager::hasPermission(UserRole::UROLE_SERVICE_TECHNICIAN, Permission::PERM_SYSTEM_DIAGNOSTICS));
    TEST_ASSERT_FALSE(AuthorizationManager::hasPermission(UserRole::UROLE_SERVICE_TECHNICIAN, Permission::PERM_PUMP_START));
    TEST_ASSERT_FALSE(AuthorizationManager::hasPermission(UserRole::UROLE_SERVICE_TECHNICIAN, Permission::PERM_USER_MANAGE));
    TEST_ASSERT_FALSE(AuthorizationManager::hasPermission(UserRole::UROLE_SERVICE_TECHNICIAN, Permission::PERM_SECURITY_AUDIT_READ));

    // ADMINISTRATOR: full management & audit
    TEST_ASSERT_TRUE(AuthorizationManager::hasPermission(UserRole::UROLE_ADMINISTRATOR, Permission::PERM_USER_MANAGE));
    TEST_ASSERT_TRUE(AuthorizationManager::hasPermission(UserRole::UROLE_ADMINISTRATOR, Permission::PERM_SECURITY_CONFIGURE));
    TEST_ASSERT_TRUE(AuthorizationManager::hasPermission(UserRole::UROLE_ADMINISTRATOR, Permission::PERM_SECURITY_AUDIT_READ));
}

void test_rest_api_rbac_user_crud_and_last_admin_protection() {
    MockClock clock;
    clock.setMillis(5000UL);
    MockKeyValueStore kv;
    kv.init();
    CredentialStore store(kv);
    PasswordHasher hasher(60UL, true);
    UserManager users(store, clock);
    SessionManager sessions(clock, users);
    LoginRateLimiter loginRl(clock);
    PhysicalAuthorizationService phys(clock);
    SecurityAuditService audit(clock);
    TransportSecurityManager trans(&kv, true /* isolated host mock test */);
    AuthenticationManager authMgr(clock, hasher, users, sessions, loginRl, phys, audit, trans);
    authMgr.init("TV-TEST01");
    authMgr.setRequirePhysicalAuthForSetup(true);

    LocalAuthProvider provider(authMgr);
    SecurityMiddleware sec(provider, clock);
    RateLimiter apiRl(clock);
    CommandGateway gw(clock);
    gw.init();
    DeviceIdentityService ident;
    ident.init();

    ApiServiceDeps deps{};
    deps.clock          = &clock;
    deps.identity       = &ident;
    deps.commandGateway = &gw;
    deps.security       = &sec;
    deps.rateLimiter    = &apiRl;
    deps.authManager    = &authMgr;
    ApiRouter router(deps);

    char bodyBuf[2048];
    auto dispatch = [&](const ApiRequest& req) -> ApiResponse {
        ApiResponse resp{};
        resp.bodyBuf = bodyBuf;
        resp.bodyCap = sizeof(bodyBuf);
        router.handleRequest(req, resp);
        return resp;
    };

    // 1. Setup without physical challenge MUST fail with 403
    ApiResponse r = dispatch(makeApiReq(
        HttpMethod::HTTP_M_POST, "/api/v1/auth/setup",
        "{\"username\":\"admin\",\"password\":\"Cobalt-Reservoir-Key-2026!\",\"authMode\":\"bearer\"}"));
    TEST_ASSERT_EQUAL_UINT16(403U, r.httpStatus);

    // 2. Grant physical setup authorization & complete setup
    TEST_ASSERT_TRUE(phys.grantPhysicalAuthorization(PhysicalAuthOperation::PHYS_OP_INITIAL_ADMIN_SETUP));
    char code[12] = {0};
    TEST_ASSERT_TRUE(phys.getActiveChallengeForGlcd(code, sizeof(code)));

    auto extractDataString = [&](const char* key, char* outVal, size_t maxLen) {
        const char* dataObj = strstr(bodyBuf, "\"data\":");
        TEST_ASSERT_NOT_NULL(dataObj);
        dataObj += 7U;
        TEST_ASSERT_EQUAL_INT(
            static_cast<int>(JsonParser::ParseStatus::JSON_OK),
            static_cast<int>(JsonParser::getString(dataObj, strlen(dataObj), key, outVal, maxLen)));
    };

    char setupJson[256];
    snprintf(setupJson, sizeof(setupJson),
             "{\"username\":\"admin\",\"displayName\":\"Primary Admin\","
             "\"password\":\"Cobalt-Reservoir-Key-2026!\",\"physicalChallenge\":\"%s\","
             "\"authMode\":\"bearer\"}",
             code);
    r = dispatch(makeApiReq(HttpMethod::HTTP_M_POST, "/api/v1/auth/setup", setupJson));
    TEST_ASSERT_EQUAL_UINT16(201U, r.httpStatus);
    char adminTok[80] = {0};
    extractDataString("accessToken", adminTok, sizeof(adminTok));

    // 3. Create VIEWER, OPERATOR, and SERVICE_TECHNICIAN via POST /api/v1/users
    r = dispatch(makeApiReq(HttpMethod::HTTP_M_POST, "/api/v1/users",
                            "{\"username\":\"viewer1\",\"role\":\"VIEWER\","
                            "\"password\":\"Emerald-Aquifer-Key-2026!\"}",
                            adminTok));
    TEST_ASSERT_EQUAL_UINT16(201U, r.httpStatus);

    r = dispatch(makeApiReq(HttpMethod::HTTP_M_POST, "/api/v1/users",
                            "{\"username\":\"oper1\",\"role\":\"OPERATOR\","
                            "\"password\":\"Amber-PumpStation-Key-2026!\"}",
                            adminTok));
    TEST_ASSERT_EQUAL_UINT16(201U, r.httpStatus);

    r = dispatch(makeApiReq(HttpMethod::HTTP_M_POST, "/api/v1/users",
                            "{\"username\":\"tech1\",\"role\":\"SERVICE_TECHNICIAN\","
                            "\"password\":\"Quartz-Diagnostics-Key-2026!\",\"serviceGrantTtlSec\":600}",
                            adminTok));
    TEST_ASSERT_EQUAL_UINT16(201U, r.httpStatus);

    // Log in all three roles
    auto loginBearer = [&](const char* u, const char* p, char* outTok, size_t maxLen) {
        char j[160];
        snprintf(j, sizeof(j), "{\"username\":\"%s\",\"password\":\"%s\",\"authMode\":\"bearer\"}", u, p);
        ApiResponse lr = dispatch(makeApiReq(HttpMethod::HTTP_M_POST, "/api/v1/auth/login", j));
        TEST_ASSERT_EQUAL_UINT16(200U, lr.httpStatus);
        extractDataString("accessToken", outTok, maxLen);
    };
    char viewerTok[80] = {0}, operTok[80] = {0}, techTok[80] = {0};
    loginBearer("viewer1", "Emerald-Aquifer-Key-2026!", viewerTok, sizeof(viewerTok));
    loginBearer("oper1", "Amber-PumpStation-Key-2026!", operTok, sizeof(operTok));
    loginBearer("tech1", "Quartz-Diagnostics-Key-2026!", techTok, sizeof(techTok));

    // 4. Enforce RBAC on REST endpoints
    // VIEWER denied pump start, users, security audit, network status
    TEST_ASSERT_EQUAL_UINT16(403U, dispatch(makeApiReq(HttpMethod::HTTP_M_POST, "/api/v1/pump/start",
                                                       "{\"durationSec\":60}", viewerTok)).httpStatus);
    TEST_ASSERT_EQUAL_UINT16(403U, dispatch(makeApiReq(HttpMethod::HTTP_M_GET, "/api/v1/users",
                                                       nullptr, viewerTok)).httpStatus);
    TEST_ASSERT_EQUAL_UINT16(403U, dispatch(makeApiReq(HttpMethod::HTTP_M_GET, "/api/v1/security/audit",
                                                       nullptr, viewerTok)).httpStatus);
    TEST_ASSERT_EQUAL_UINT16(200U, dispatch(makeApiReq(HttpMethod::HTTP_M_GET, "/api/v1/auth/me",
                                                       nullptr, viewerTok)).httpStatus);

    // OPERATOR allowed pump stop (202 queued) but denied user management & sensor selection
    TEST_ASSERT_EQUAL_UINT16(202U, dispatch(makeApiReq(HttpMethod::HTTP_M_POST, "/api/v1/pump/stop",
                                                       "{\"reason\":\"manual\"}", operTok)).httpStatus);
    TEST_ASSERT_EQUAL_UINT16(403U, dispatch(makeApiReq(HttpMethod::HTTP_M_GET, "/api/v1/users",
                                                       nullptr, operTok)).httpStatus);

    // SERVICE_TECHNICIAN allowed calibration start (200) but denied pump start & user management
    TEST_ASSERT_EQUAL_UINT16(200U, dispatch(makeApiReq(HttpMethod::HTTP_M_POST, "/api/v1/calibration/start",
                                                       "{\"sensorType\":\"PRESSURE_HX710\"}", techTok)).httpStatus);
    TEST_ASSERT_EQUAL_UINT16(403U, dispatch(makeApiReq(HttpMethod::HTTP_M_POST, "/api/v1/pump/start",
                                                       "{\"durationSec\":60}", techTok)).httpStatus);
    TEST_ASSERT_EQUAL_UINT16(403U, dispatch(makeApiReq(HttpMethod::HTTP_M_GET, "/api/v1/users",
                                                       nullptr, techTok)).httpStatus);

    // 5. Last active admin protection (admin userId = 1 cannot be deleted, disabled, or demoted!)
    TEST_ASSERT_EQUAL_UINT16(409U, dispatch(makeApiReq(HttpMethod::HTTP_M_DELETE, "/api/v1/users/1",
                                                       nullptr, adminTok)).httpStatus);
    TEST_ASSERT_EQUAL_UINT16(409U, dispatch(makeApiReq(HttpMethod::HTTP_M_PATCH, "/api/v1/users/1",
                                                       "{\"role\":\"OPERATOR\"}", adminTok)).httpStatus);
    TEST_ASSERT_EQUAL_UINT16(409U, dispatch(makeApiReq(HttpMethod::HTTP_M_PATCH, "/api/v1/users/1",
                                                       "{\"status\":\"DISABLED\"}", adminTok)).httpStatus);

    // 6. Role change on oper1 immediately revokes oper1's existing session!
    TEST_ASSERT_EQUAL_UINT16(200U, dispatch(makeApiReq(HttpMethod::HTTP_M_PATCH, "/api/v1/users/3",
                                                       "{\"role\":\"VIEWER\"}", adminTok)).httpStatus);
    TEST_ASSERT_EQUAL_UINT16(401U, dispatch(makeApiReq(HttpMethod::HTTP_M_GET, "/api/v1/auth/me",
                                                       nullptr, operTok)).httpStatus);
}

void test_strict_transport_security_fails_closed_without_tls() {
    MockClock clock;
    clock.setMillis(1000UL);
    MockKeyValueStore kv;
    kv.init();
    CredentialStore store(kv);
    PasswordHasher hasher(60UL, true);
    UserManager users(store, clock);
    SessionManager sessions(clock, users);
    LoginRateLimiter loginRl(clock);
    PhysicalAuthorizationService phys(clock);
    SecurityAuditService audit(clock);
    // Strict production mode (allowIsolatedMockHttp = false) & NO cert/key in tv_tls!
    TransportSecurityManager trans(&kv, false);
    AuthenticationManager authMgr(clock, hasher, users, sessions, loginRl, phys, audit, trans);
    authMgr.init("TV-PROD01");

    LocalAuthProvider provider(authMgr);
    SecurityMiddleware sec(provider, clock);
    RateLimiter apiRl(clock);
    DeviceIdentityService ident;
    ident.init();

    ApiServiceDeps deps{};
    deps.clock       = &clock;
    deps.identity    = &ident;
    deps.security    = &sec;
    deps.rateLimiter = &apiRl;
    deps.authManager = &authMgr;
    ApiRouter router(deps);

    char buf[1024];
    auto dispatch = [&](const ApiRequest& req) -> ApiResponse {
        ApiResponse resp{};
        resp.bodyBuf = buf;
        resp.bodyCap = sizeof(buf);
        router.handleRequest(req, resp);
        return resp;
    };

    // Public discovery & auth status remain readable (non-sensitive)
    TEST_ASSERT_EQUAL_UINT16(200U, dispatch(makeApiReq(HttpMethod::HTTP_M_GET, "/api/v1/device")).httpStatus);
    TEST_ASSERT_EQUAL_UINT16(200U, dispatch(makeApiReq(HttpMethod::HTTP_M_GET, "/api/v1/auth/status")).httpStatus);

    // Sensitive authenticated & login endpoints MUST fail closed with 503 (zero plaintext downgrade!)
    TEST_ASSERT_EQUAL_UINT16(
        503U, dispatch(makeApiReq(HttpMethod::HTTP_M_POST, "/api/v1/auth/login",
                                  "{\"username\":\"admin\",\"password\":\"Admin-Master-Passphrase-2026!\"}"))
                  .httpStatus);
    TEST_ASSERT_EQUAL_UINT16(
        503U, dispatch(makeApiReq(HttpMethod::HTTP_M_GET, "/api/v1/pump/status")).httpStatus);
    TEST_ASSERT_TRUE(strstr(buf, "TRANSPORT_SECURITY_REQUIRED") != nullptr);
}

}  // namespace

void setUp() {}
void tearDown() {}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_complete_rbac_permission_matrix);
    RUN_TEST(test_rest_api_rbac_user_crud_and_last_admin_protection);
    RUN_TEST(test_strict_transport_security_fails_closed_without_tls);
    return UNITY_END();
}
