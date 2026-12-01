#include <string.h>
#include <unity.h>

#include "ApiRouter.h"
#include "CommandGateway.h"
#include "MockBoardHal.h"
#include "PumpController.h"
#include "RateLimiter.h"
#include "SafetyManager.h"
#include "SecurityMiddleware.h"
#include "SensorManager.h"

using namespace tankview::api;
using namespace tankview::commands;
using namespace tankview::security;
using namespace tankview::ratelimit;
using namespace tankview::sensors;
using namespace tankview::pump;
using namespace tankview::safety;
using namespace tankview::hal;

void setUp() {}
void tearDown() {}

namespace {
ApiRequest makeJsonReq(HttpMethod m, const char* path, const char* body = nullptr) {
    ApiRequest r{};
    r.method = m;
    strncpy(r.uri, path, sizeof(r.uri) - 1U);
    strncpy(r.path, path, sizeof(r.path) - 1U);
    strncpy(r.identity.clientIp, "192.168.1.51", sizeof(r.identity.clientIp) - 1U);
    strncpy(r.identity.requestId, "req-cmd", sizeof(r.identity.requestId) - 1U);
    if (body != nullptr) {
        strncpy(r.contentType, "application/json", sizeof(r.contentType) - 1U);
        r.body    = body;
        r.bodyLen = strlen(body);
    }
    return r;
}
}  // namespace

void test_command_gateway_lifecycle_async_result_and_lookup() {
    MockClock clk;
    CommandGateway gw(clk);
    TEST_ASSERT_TRUE(gw.init());

    MockTestAuthProvider authProv;
    authProv.setForcedContext(true, AuthRole::ROLE_ADMINISTRATOR);
    SecurityMiddleware sec(authProv, clk);
    RateLimiter rl(clk);

    ApiServiceDeps deps{};
    deps.clock          = &clk;
    deps.security       = &sec;
    deps.rateLimiter    = &rl;
    deps.commandGateway = &gw;
    ApiRouter router(deps);

    char buf[2048];
    ApiResponse resp{};
    resp.bodyBuf = buf;
    resp.bodyCap = sizeof(buf);

    // Submit bounded manual pump start -> 202 Accepted with commandId
    router.handleRequest(
        makeJsonReq(HttpMethod::HTTP_M_POST, "/api/v1/pump/start",
                    "{\"durationSec\":120,\"commandKey\":\"k-1\"}"),
        resp);
    TEST_ASSERT_EQUAL_UINT16(202U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"commandId\":\"cmd-1001\""));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"status\":\"QUEUED\""));

    // Simulate Core 1 dequeue + SafetyManager rejection
    GatewayCommand cmd{};
    TEST_ASSERT_TRUE(gw.dequeueNext(cmd));
    TEST_ASSERT_EQUAL_UINT32(120UL, cmd.durationSec);
    TEST_ASSERT_TRUE(gw.updateResult(cmd.numericId, GatewayCommandState::GSTATE_REJECTED,
                                     "PRODUCTION_RELAY_PROHIBITED", "relay_locked_off", 1U));

    // Retrieve final asynchronous result via GET /api/v1/commands/cmd-1001
    router.handleRequest(makeJsonReq(HttpMethod::HTTP_M_GET, "/api/v1/commands/cmd-1001"), resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"status\":\"REJECTED\""));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"PRODUCTION_RELAY_PROHIBITED\""));
}

void test_duplicate_expired_queue_exhaustion_and_estop_preemption() {
    MockClock clk;
    CommandGateway gw(clk);
    gw.init();

    // 1. Duplicate rejection
    GatewayCommand c1{};
    c1.type = GatewayCommandType::GCMD_PUMP_START_MANUAL;
    strncpy(c1.clientDedupKey, "dup-42", sizeof(c1.clientDedupKey) - 1U);
    TEST_ASSERT_TRUE(gw.submit(c1).accepted);
    const CommandSubmitOutcome dupOut = gw.submit(c1);
    TEST_ASSERT_FALSE(dupOut.accepted);
    TEST_ASSERT_EQUAL_UINT16(409U, dupOut.httpStatus);

    // 2. Expired command rejected immediately & sweeper expires stale queued commands
    GatewayCommand expired{};
    expired.type        = GatewayCommandType::GCMD_PUMP_START_MANUAL;
    expired.expiresAtMs = 100UL;
    clk.advanceMs(200UL);
    const CommandSubmitOutcome expOut = gw.submit(expired);
    TEST_ASSERT_FALSE(expOut.accepted);
    TEST_ASSERT_EQUAL_UINT16(422U, expOut.httpStatus);

    // 3. Fill queue to capacity (8) -> normal command rejected with 503, E-stop preempts!
    for (size_t i = 0U; i < 7U; ++i) {
        GatewayCommand n{};
        n.type = GatewayCommandType::GCMD_CONFIG_PATCH;
        TEST_ASSERT_TRUE(gw.submit(n).accepted);
    }
    GatewayCommand overflow{};
    overflow.type = GatewayCommandType::GCMD_CONFIG_PATCH;
    TEST_ASSERT_EQUAL_UINT16(503U, gw.submit(overflow).httpStatus);

    GatewayCommand estop{};
    estop.type = GatewayCommandType::GCMD_PUMP_EMERGENCY_STOP;
    TEST_ASSERT_TRUE(gw.submit(estop).accepted);

    // E-stop MUST dequeue FIRST ahead of all normal commands!
    GatewayCommand first{};
    TEST_ASSERT_TRUE(gw.dequeueNext(first));
    TEST_ASSERT_EQUAL(static_cast<int>(GatewayCommandType::GCMD_PUMP_EMERGENCY_STOP),
                      static_cast<int>(first.type));
}

void test_pump_manual_duration_bounds_and_safety_retains_final_veto() {
    MockClock clk;
    MockRelay relay(true, true /* safetyLockedOff */);
    relay.initSafeOff();
    SensorManager sm(clk);
    SafetyManager safety(clk, sm, nullptr, nullptr, nullptr, nullptr, false);
    safety.init();
    PumpController pump(relay, clk, sm, safety, true);
    pump.init(PumpConfiguration::createSafeDefault(), PumpMode::MANUAL, 1U);

    MockTestAuthProvider authProv;
    authProv.setForcedContext(true, AuthRole::ROLE_ADMINISTRATOR);
    SecurityMiddleware sec(authProv, clk);
    RateLimiter rl(clk);
    CommandGateway gw(clk);
    gw.init();

    ApiServiceDeps deps{};
    deps.clock          = &clk;
    deps.security       = &sec;
    deps.rateLimiter    = &rl;
    deps.commandGateway = &gw;
    deps.pumpController = &pump;
    deps.safetyManager  = &safety;
    ApiRouter router(deps);

    char buf[2048];
    ApiResponse resp{};
    resp.bodyBuf = buf;
    resp.bodyCap = sizeof(buf);

    // Missing bounded duration -> 422
    router.handleRequest(makeJsonReq(HttpMethod::HTTP_M_POST, "/api/v1/pump/start", "{}"), resp);
    TEST_ASSERT_EQUAL_UINT16(422U, resp.httpStatus);

    // Excessive duration (> maxManualRuntimeSec) -> 422
    router.handleRequest(
        makeJsonReq(HttpMethod::HTTP_M_POST, "/api/v1/pump/start", "{\"durationSec\":99999}"),
        resp);
    TEST_ASSERT_EQUAL_UINT16(422U, resp.httpStatus);

    // Valid REST submission queues command — NEVER directly energizes physical relay!
    router.handleRequest(
        makeJsonReq(HttpMethod::HTTP_M_POST, "/api/v1/pump/start", "{\"durationSec\":60}"), resp);
    TEST_ASSERT_EQUAL_UINT16(202U, resp.httpStatus);
    TEST_ASSERT_FALSE(relay.isEnergized());

    // Even when dequeued by Core 1, SafetyManager vetoes physical relay activation!
    GatewayCommand cmd{};
    TEST_ASSERT_TRUE(gw.dequeueNext(cmd));
    const PumpCommandResult pr = pump.submitCommand(
        PumpCommand::makeStart(cmd.numericId, PumpCommandSource::LOCAL_WEB, clk.millis(),
                               cmd.durationSec, true));
    pump.tick();
    TEST_ASSERT_NOT_EQUAL(static_cast<int>(PumpCommandResultCode::ACCEPTED),
                          static_cast<int>(pr.code));
    TEST_ASSERT_FALSE(relay.isEnergized());

    // Predictive mode activation rejected with 422
    router.handleRequest(
        makeJsonReq(HttpMethod::HTTP_M_PUT, "/api/v1/pump/mode", "{\"mode\":\"PREDICTIVE\"}"),
        resp);
    TEST_ASSERT_EQUAL_UINT16(422U, resp.httpStatus);
}

void test_fault_ack_never_clears_and_reset_requires_confirmation_and_safety() {
    MockClock clk;
    SensorManager sm(clk);
    SafetyManager safety(clk, sm, nullptr, nullptr, nullptr, nullptr, false);
    safety.init();
    safety.triggerEmergencyStop(1000UL);
    TEST_ASSERT_TRUE(safety.isLockoutActive());

    MockTestAuthProvider authProv;
    authProv.setForcedContext(true, AuthRole::ROLE_ADMINISTRATOR);
    SecurityMiddleware sec(authProv, clk);
    RateLimiter rl(clk);
    CommandGateway gw(clk);
    gw.init();

    ApiServiceDeps deps{};
    deps.clock          = &clk;
    deps.security       = &sec;
    deps.rateLimiter    = &rl;
    deps.commandGateway = &gw;
    deps.safetyManager  = &safety;
    ApiRouter router(deps);

    char buf[2048];
    ApiResponse resp{};
    resp.bodyBuf = buf;
    resp.bodyCap = sizeof(buf);

    // Acknowledge queued via gateway; explicitly states it does not clear unsafe condition
    router.handleRequest(
        makeJsonReq(HttpMethod::HTTP_M_POST, "/api/v1/faults/acknowledge", "{}"), resp);
    TEST_ASSERT_EQUAL_UINT16(202U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"clearsActiveUnsafeCondition\":false"));

    // Reset without confirmed=true -> 422
    router.handleRequest(makeJsonReq(HttpMethod::HTTP_M_POST, "/api/v1/faults/reset", "{}"), resp);
    TEST_ASSERT_EQUAL_UINT16(422U, resp.httpStatus);

    // Reset with confirmed=true -> 202, autoStartsPump=false
    router.handleRequest(
        makeJsonReq(HttpMethod::HTTP_M_POST, "/api/v1/faults/reset", "{\"confirmed\":true}"), resp);
    TEST_ASSERT_EQUAL_UINT16(202U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"autoStartsPump\":false"));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_command_gateway_lifecycle_async_result_and_lookup);
    RUN_TEST(test_duplicate_expired_queue_exhaustion_and_estop_preemption);
    RUN_TEST(test_pump_manual_duration_bounds_and_safety_retains_final_veto);
    RUN_TEST(test_fault_ack_never_clears_and_reset_requires_confirmation_and_safety);
    return UNITY_END();
}
