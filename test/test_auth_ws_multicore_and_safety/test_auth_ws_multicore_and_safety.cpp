#include <stdio.h>
#include <string.h>
#include <unity.h>

#include "AuthenticationManager.h"
#include "CommandGateway.h"
#include "DeviceIdentity.h"
#include "InterCoreCommunication.h"
#include "MockBoardHal.h"
#include "MockHttpTransport.h"
#include "MockKeyValueStore.h"
#include "PumpController.h"
#include "RateLimiter.h"
#include "SafetyManager.h"
#include "SecurityMiddleware.h"
#include "SensorManager.h"
#include "TaskManager.h"
#include "TelemetryService.h"
#include "WebSocketManager.h"

using namespace tankview::auth;
using namespace tankview::commands;
using namespace tankview::hal;
using namespace tankview::identity;
using namespace tankview::pump;
using namespace tankview::ratelimit;
using namespace tankview::safety;
using namespace tankview::security;
using namespace tankview::sensors;
using namespace tankview::storage;
using namespace tankview::tasks;
using namespace tankview::telemetry;
using namespace tankview::webserver;
using namespace tankview::ws;

namespace {

void test_websocket_auth_topic_rbac_heartbeat_non_extension_and_revocation_disconnect() {
    MockClock clock;
    clock.setMillis(1000UL);
    MockKeyValueStore kv;
    kv.init();
    CredentialStore store(kv);
    PasswordHasher hasher(40UL, true);
    UserManager users(store, clock);
    SessionManager sessions(clock, users);
    sessions.setTimeouts(30UL, 300UL);  // 30 s idle timeout
    LoginRateLimiter loginRl(clock);
    PhysicalAuthorizationService phys(clock);
    SecurityAuditService audit(clock);
    TransportSecurityManager trans(&kv, true);
    AuthenticationManager authMgr(clock, hasher, users, sessions, loginRl, phys, audit, trans);
    authMgr.init("TV-WS01");
    authMgr.setRequirePhysicalAuthForSetup(false);

    AuthOutcome admin = authMgr.completeInitialSetup("admin", "Admin",
                                                     "Silver-Reservoir-Passphrase-2026!", nullptr,
                                                     "192.168.1.40",
                                                     SessionAuthMethod::SESS_BEARER_API);
    TEST_ASSERT_TRUE(admin.ok);
    TEST_ASSERT_TRUE(authMgr.createUserAccount(admin.userId, "viewer1", "Viewer",
                                               UserRole::UROLE_VIEWER,
                                               "Copper-Reservoir-Passphrase-2026!")
                         .ok);
    AuthOutcome viewer = authMgr.authenticateCredentials("viewer1",
                                                         "Copper-Reservoir-Passphrase-2026!",
                                                         SessionAuthMethod::SESS_COOKIE_BROWSER,
                                                         "192.168.1.41");
    TEST_ASSERT_TRUE(viewer.ok);

    LocalAuthProvider provider(authMgr);
    SecurityMiddleware sec(provider, clock);
    RateLimiter rl(clock);
    WebSocketManager wsMgr(clock, sec, rl);
    wsMgr.attachAuthenticationManager(&authMgr);
    MockHttpTransport mockTx;
    wsMgr.attachFrameSink(&mockTx);

    AggregatedTelemetrySnapshot snap{};
    snap.bootId = 1UL;

    // 1. Unauthenticated upgrade rejected (401)
    RequestIdentity unauthId{};
    strncpy(unauthId.clientIp, "192.168.1.42", sizeof(unauthId.clientIp) - 1U);
    TEST_ASSERT_EQUAL_UINT16(401U, wsMgr.handleConnect(10, unauthId));

    // 2. Single-use WS ticket connects once, replay MUST fail (401)!
    char ticket[48] = {0};
    TEST_ASSERT_TRUE(authMgr.issueWsTicket(viewer.sessionId, ticket, sizeof(ticket)));
    RequestIdentity wsId{};
    strncpy(wsId.clientIp, "192.168.1.41", sizeof(wsId.clientIp) - 1U);
    strncpy(wsId.wsTicket, ticket, sizeof(wsId.wsTicket) - 1U);
    TEST_ASSERT_EQUAL_UINT16(101U, wsMgr.handleConnect(11, wsId));
    TEST_ASSERT_EQUAL_UINT16(401U, wsMgr.handleConnect(12, wsId));  // Replay blocked!

    // 3. Per-topic RBAC: VIEWER allowed pump.status, denied system.health & configuration.changed!
    const char* subMsg =
        "{\"action\":\"subscribe\",\"topics\":[\"pump.status\",\"system.health\",\"configuration.changed\"]}";
    wsMgr.handleIncomingText(11, subMsg, strlen(subMsg), snap);
    const uint32_t mask = wsMgr.getClientSubscriptionMask(11);
    TEST_ASSERT_TRUE((mask & (1UL << static_cast<uint8_t>(WsTopic::TOPIC_PUMP_STATUS))) != 0UL);
    TEST_ASSERT_TRUE((mask & (1UL << static_cast<uint8_t>(WsTopic::TOPIC_SYSTEM_HEALTH))) == 0UL);
    TEST_ASSERT_TRUE((mask & (1UL << static_cast<uint8_t>(WsTopic::TOPIC_CONFIGURATION_CHANGED))) == 0UL);

    // 4. WebSocket heartbeats MUST NOT extend session idle timeout!
    for (int i = 0; i < 4; ++i) {
        clock.advanceMs(10000UL);
        wsMgr.tick(snap);  // Emits heartbeat at 15 s, advances to 40 s > 30 s idle timeout!
    }
    TEST_ASSERT_FALSE(wsMgr.isClientConnected(11));  // Automatically disconnected on idle expiry!

    // 5. Explicit session revocation disconnects live WS client on next tick!
    AuthOutcome admin2 = authMgr.authenticateCredentials("admin",
                                                         "Silver-Reservoir-Passphrase-2026!",
                                                         SessionAuthMethod::SESS_BEARER_API,
                                                         "192.168.1.40");
    TEST_ASSERT_TRUE(admin2.ok);
    RequestIdentity adminWsId{};
    strncpy(adminWsId.clientIp, "192.168.1.40", sizeof(adminWsId.clientIp) - 1U);
    snprintf(adminWsId.authHeader, sizeof(adminWsId.authHeader), "Bearer %s", admin2.rawTokenHex);
    TEST_ASSERT_EQUAL_UINT16(101U, wsMgr.handleConnect(20, adminWsId));
    TEST_ASSERT_TRUE(wsMgr.isClientConnected(20));

    authMgr.logoutSession(admin2.sessionId, "rest");
    wsMgr.tick(snap);
    TEST_ASSERT_FALSE(wsMgr.isClientConnected(20));
}

void test_command_gateway_session_revalidation_and_safety_non_bypass() {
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
    authMgr.init("TV-GW01");
    authMgr.setRequirePhysicalAuthForSetup(false);

    AuthOutcome admin = authMgr.completeInitialSetup("admin", "Admin",
                                                     "Gateway-Safe-Passphrase-2026!!", nullptr,
                                                     "192.168.1.60",
                                                     SessionAuthMethod::SESS_BEARER_API);
    TEST_ASSERT_TRUE(admin.ok);

    CommandGateway gw(clock);
    gw.init();

    // Queue remote manual start command bound to admin's active session
    GatewayCommand cmd{};
    cmd.type               = GatewayCommandType::GCMD_PUMP_START_MANUAL;
    cmd.source             = GatewayCommandSource::GSRC_REST_API;
    cmd.requiredPermission = static_cast<uint8_t>(Permission::PERM_PUMP_START);
    cmd.auth.authenticated = true;
    cmd.auth.role          = AuthRole::ROLE_ADMINISTRATOR;
    cmd.auth.userId        = admin.userId;
    cmd.auth.credentialRevision = 1UL;
    strncpy(cmd.auth.sessionId, admin.sessionId, sizeof(cmd.auth.sessionId) - 1U);
    cmd.durationSec = 120UL;

    CommandSubmitOutcome out = gw.submit(cmd);
    TEST_ASSERT_TRUE(out.accepted);

    // Revoke session BEFORE Core 1 dequeues -> revalidatePendingAuthorizations MUST reject it!
    authMgr.logoutSession(admin.sessionId, "rest");
    gw.revalidatePendingAuthorizations(&authMgr);
    TEST_ASSERT_EQUAL_UINT32(0U, static_cast<uint32_t>(gw.getQueueDepth()));

    CommandResultRecord res{};
    TEST_ASSERT_TRUE(gw.findResultByNumericId(out.numericId, res));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(GatewayCommandState::GSTATE_REJECTED),
                          static_cast<int>(res.state));
    TEST_ASSERT_EQUAL_STRING("SESSION_REVOKED_OR_EXPIRED", res.rejectionReason);

    // End-to-end safety invariant: authenticated ADMINISTRATOR NEVER bypasses SafetyManager or relay lock!
    MockRelay lockedRelay(true, true /* safetyLockedOff */);
    SensorManager sensorMgr(clock);
    SafetyManager safetyMgr(clock, sensorMgr, nullptr, nullptr, nullptr, nullptr,
                            false /* production */);
    safetyMgr.init(SafetyPolicyConfig::createProductionDefault());
    PumpController pumpCtrl(lockedRelay, clock, sensorMgr, safetyMgr, true /* physical */);
    safetyMgr.triggerEmergencyStop(clock.millis());

    const PumpCommandResult pr = pumpCtrl.submitCommand(
        PumpCommand::makeStart(500UL, PumpCommandSource::LOCAL_WEB, clock.millis(), 60UL, true,
                               "admin_authenticated_start"));
    TEST_ASSERT_TRUE(pr.code != PumpCommandResultCode::ACCEPTED);
    TEST_ASSERT_FALSE(lockedRelay.isEnergized());
}

void test_multicore_auth_worker_isolation_and_serialized_queue() {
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
    authMgr.init("TV-MC01");
    authMgr.setRequirePhysicalAuthForSetup(false);
    TEST_ASSERT_TRUE(authMgr.completeInitialSetup("admin", "Admin",
                                                  "Multicore-Worker-Passphrase-26!", nullptr,
                                                  "192.168.1.70",
                                                  SessionAuthMethod::SESS_BEARER_API)
                         .ok);

    // Verify 6th FreeRTOS task specification: AUTH_WORKER strictly pinned to Core 0, Priority 1!
    const TaskSpec& authSpec = getTaskSpec(TaskId::AUTH_WORKER);
    const TaskSpec& ctrlSpec = getTaskSpec(TaskId::CONTROL_SAFETY);
    TEST_ASSERT_EQUAL_UINT8(0U, authSpec.coreAffinity);
    TEST_ASSERT_EQUAL_UINT8(1U, authSpec.priority);
    TEST_ASSERT_EQUAL_UINT32(tankview::app_config::TASK_AUTH_WORKER_STACK_BYTES, authSpec.stackBytes);
    TEST_ASSERT_EQUAL_UINT8(1U, ctrlSpec.coreAffinity);
    TEST_ASSERT_GREATER_THAN_UINT8(authSpec.priority, ctrlSpec.priority);

    // Enqueue 2 async login jobs & verify AuthWorker processes them one-by-one on Core 0
    const uint32_t j1 = authMgr.enqueueAsyncLogin("admin", "Multicore-Worker-Passphrase-26!",
                                                  SessionAuthMethod::SESS_BEARER_API, "192.168.1.70");
    const uint32_t j2 = authMgr.enqueueAsyncLogin("admin", "Wrong-Worker-Passphrase-2026!!",
                                                  SessionAuthMethod::SESS_BEARER_API, "192.168.1.71");
    TEST_ASSERT_GREATER_THAN_UINT32(0UL, j1);
    TEST_ASSERT_GREATER_THAN_UINT32(0UL, j2);
    TEST_ASSERT_EQUAL_UINT8(2U, authMgr.getWorkerQueueDepth());

    InterCoreHub hub;
    hub.init();
    TaskManager tm(clock, hub);
    struct Ctx {
        AuthenticationManager* am;
        uint32_t ctrlTicks;
    } ctx{&authMgr, 0UL};

    TaskCallbacks cb(
        [](void* c) { static_cast<Ctx*>(c)->ctrlTicks++; }, nullptr, nullptr, nullptr, &ctx,
        nullptr, [](void* c) { static_cast<Ctx*>(c)->am->processWorkerStep(); });
    TEST_ASSERT_TRUE(tm.startTasks(cb));

    tm.runSingleStep(TaskId::CONTROL_SAFETY);
    tm.runSingleStep(TaskId::AUTH_WORKER);  // Processes j1
    tm.runSingleStep(TaskId::CONTROL_SAFETY);
    tm.runSingleStep(TaskId::AUTH_WORKER);  // Processes j2

    TEST_ASSERT_EQUAL_UINT32(2UL, ctx.ctrlTicks);
    AuthOutcome o1{}, o2{};
    TEST_ASSERT_TRUE(authMgr.popCompletedWork(j1, o1));
    TEST_ASSERT_TRUE(authMgr.popCompletedWork(j2, o2));
    TEST_ASSERT_TRUE(o1.ok);
    TEST_ASSERT_FALSE(o2.ok);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(AuthResultCode::AUTH_INVALID_CREDENTIALS),
                          static_cast<int>(o2.code));
}

}  // namespace

void setUp() {}
void tearDown() {}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_websocket_auth_topic_rbac_heartbeat_non_extension_and_revocation_disconnect);
    RUN_TEST(test_command_gateway_session_revalidation_and_safety_non_bypass);
    RUN_TEST(test_multicore_auth_worker_isolation_and_serialized_queue);
    return UNITY_END();
}
