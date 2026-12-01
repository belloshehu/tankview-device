#include <stdio.h>
#include <string.h>
#include <unity.h>

#include "DeviceIdentity.h"
#include "InterCoreCommunication.h"
#include "MockBoardHal.h"
#include "MockHttpTransport.h"
#include "RateLimiter.h"
#include "SecurityMiddleware.h"
#include "TelemetryService.h"
#include "TimeService.h"
#include "WebSocketManager.h"

using namespace tankview::ws;
using namespace tankview::telemetry;
using namespace tankview::webserver;
using namespace tankview::security;
using namespace tankview::ratelimit;
using namespace tankview::tasks;
using namespace tankview::identity;
using namespace tankview::timesvc;
using namespace tankview::commands;
using namespace tankview::hal;

void setUp() {}
void tearDown() {}

namespace {
RequestIdentity makeWsId(const char* ip, const char* authHdr = nullptr) {
    RequestIdentity id{};
    strncpy(id.clientIp, ip, sizeof(id.clientIp) - 1U);
    if (authHdr != nullptr) {
        strncpy(id.authHeader, authHdr, sizeof(id.authHeader) - 1U);
    }
    return id;
}
}  // namespace

void test_ws_auth_rejection_and_per_topic_authorization() {
    MockClock clk;
    MockTestAuthProvider authProv;
    SecurityMiddleware sec(authProv, clk);
    RateLimiter rl(clk);
    WebSocketManager ws(clk, sec, rl);
    MockHttpTransport transport;
    transport.start(80U, {});
    ws.attachFrameSink(&transport);

    // 1. Unauthenticated upgrade rejected -> 401
    TEST_ASSERT_EQUAL_UINT16(401U, ws.handleConnect(10, makeWsId("192.168.1.10")));
    TEST_ASSERT_FALSE(ws.isClientConnected(10));

    // 2. VIEWER authenticated upgrade -> 101
    TEST_ASSERT_EQUAL_UINT16(
        101U, ws.handleConnect(11, makeWsId("192.168.1.11", "MockRole VIEWER")));
    TEST_ASSERT_TRUE(ws.isClientConnected(11));

    // 3. VIEWER can subscribe to pump.status but is FORBIDDEN on ADMIN topic system.health!
    AggregatedTelemetrySnapshot snap{};
    snap.bootId = 1U;
    const char* subMsg = "{\"action\":\"subscribe\",\"topics\":[\"pump.status\",\"system.health\"]}";
    ws.handleIncomingText(11, subMsg, strlen(subMsg), snap);

    const uint32_t mask = ws.getClientSubscriptionMask(11);
    TEST_ASSERT_TRUE((mask & (1UL << static_cast<uint8_t>(WsTopic::TOPIC_PUMP_STATUS))) != 0UL);
    TEST_ASSERT_FALSE((mask & (1UL << static_cast<uint8_t>(WsTopic::TOPIC_SYSTEM_HEALTH))) != 0UL);
}

void test_ws_telemetry_aggregation_coalescing_sequence_and_null_timestamp() {
    MockClock clk;
    InterCoreHub hub;
    hub.init();
    DeviceIdentityService id;
    id.init();
    TimeService ts(clk, nullptr);
    ts.init();
    TelemetryService tele(clk, hub, id, &ts);

    ControlStateSnapshot cs{};
    cs.snapshotSequence            = 1U;
    cs.configRevision              = 2U;
    cs.pumpTelemetry.pumpState     = tankview::pump::PumpState::IDLE;
    cs.safetyTelemetry.safetyState = tankview::safety::SafetyState::NORMAL;
    hub.publishControlSnapshot(cs);

    MockTestAuthProvider authProv;
    SecurityMiddleware sec(authProv, clk);
    RateLimiter rl(clk);
    WebSocketManager ws(clk, sec, rl);
    MockHttpTransport transport;
    transport.start(80U, {});
    ws.attachFrameSink(&transport);

    TEST_ASSERT_EQUAL_UINT16(
        101U, ws.handleConnect(20, makeWsId("192.168.1.20", "MockRole ADMINISTRATOR")));
    const TelemetryPublishMask m1 = tele.refresh();
    const AggregatedTelemetrySnapshot s1 = tele.getSnapshot();

    const char* sub = "{\"action\":\"subscribe\",\"topics\":[\"pump.status\"]}";
    ws.handleIncomingText(20, sub, strlen(sub), s1);
    TEST_ASSERT_NOT_NULL(strstr(transport.getLastWsFrame(), "\"type\":\"snapshot\""));
    TEST_ASSERT_NOT_NULL(strstr(transport.getLastWsFrame(), "\"timestamp\":null"));

    ws.publishTelemetryMask(s1, m1);
    TEST_ASSERT_NOT_NULL(strstr(transport.getLastWsFrame(), "\"topic\":\"pump.status\""));
    TEST_ASSERT_TRUE(ws.getStats().currentSequence >= 2UL);
}

void test_ws_max_clients_heartbeat_idle_timeout_and_slow_client_eviction() {
    MockClock clk;
    MockTestAuthProvider authProv;
    SecurityMiddleware sec(authProv, clk);
    RateLimiter rl(clk);
    WebSocketManager ws(clk, sec, rl);
    MockHttpTransport transport;
    transport.start(80U, {});
    ws.attachFrameSink(&transport);

    // Fill max 4 clients -> 5th rejected with 503
    for (int fd = 1; fd <= 4; ++fd) {
        char ip[24];
        snprintf(ip, sizeof(ip), "192.168.1.%d", 30 + fd);
        TEST_ASSERT_EQUAL_UINT16(101U, ws.handleConnect(fd, makeWsId(ip, "MockRole VIEWER")));
    }
    TEST_ASSERT_EQUAL_UINT16(
        503U, ws.handleConnect(5, makeWsId("192.168.1.35", "MockRole VIEWER")));

    // Heartbeat after 15 s
    AggregatedTelemetrySnapshot snap{};
    snap.bootId = 1U;
    clk.advanceMs(tankview::app_config::WS_HEARTBEAT_INTERVAL_MS + 100UL);
    ws.tick(snap);
    TEST_ASSERT_NOT_NULL(strstr(transport.getLastWsFrame(), "\"type\":\"heartbeat\""));

    // Idle timeout disconnects all 4 after 45 s inactivity
    clk.advanceMs(tankview::app_config::WS_IDLE_TIMEOUT_MS);
    ws.tick(snap);
    TEST_ASSERT_EQUAL_UINT32(0U, static_cast<uint32_t>(ws.getActiveClientCount()));
    TEST_ASSERT_EQUAL_UINT32(4UL, ws.getStats().idleClientsDisconnected);

    // Slow client backpressure -> dropped frames -> evicted without RAM blowup!
    TEST_ASSERT_EQUAL_UINT16(
        101U, ws.handleConnect(99, makeWsId("192.168.1.99", "MockRole ADMINISTRATOR")));
    const char* sub = "{\"action\":\"subscribe\",\"topics\":[\"command.result\"]}";
    ws.handleIncomingText(99, sub, strlen(sub), snap);

    transport.setSimulateSlowWsClient(true);
    CommandResultRecord cr{};
    strncpy(cr.commandId, "cmd-1001", sizeof(cr.commandId) - 1U);
    cr.state = GatewayCommandState::GSTATE_COMPLETED;
    for (int i = 0; i < 15; ++i) {
        ws.publishCommandResult(cr, snap);
    }
    TEST_ASSERT_FALSE(ws.isClientConnected(99));
    TEST_ASSERT_TRUE(ws.getStats().slowClientsEvicted >= 1UL);
}

void test_ws_rejects_direct_hardware_manipulation_and_broadcasts_command_results() {
    MockClock clk;
    MockTestAuthProvider authProv;
    SecurityMiddleware sec(authProv, clk);
    RateLimiter rl(clk);
    WebSocketManager ws(clk, sec, rl);
    MockHttpTransport transport;
    transport.start(80U, {});
    ws.attachFrameSink(&transport);

    TEST_ASSERT_EQUAL_UINT16(
        101U, ws.handleConnect(42, makeWsId("192.168.1.42", "MockRole ADMINISTRATOR")));
    AggregatedTelemetrySnapshot snap{};
    snap.bootId = 2U;

    const char* badAct = "{\"action\":\"relay_on\",\"gpio\":25}";
    ws.handleIncomingText(42, badAct, strlen(badAct), snap);
    TEST_ASSERT_NOT_NULL(strstr(transport.getLastWsFrame(), "ACTION_NOT_PERMITTED_USE_REST"));

    const char* sub = "{\"action\":\"subscribe\",\"topics\":[\"command.result\"]}";
    ws.handleIncomingText(42, sub, strlen(sub), snap);

    CommandResultRecord cr{};
    strncpy(cr.commandId, "cmd-2001", sizeof(cr.commandId) - 1U);
    cr.type  = GatewayCommandType::GCMD_PUMP_START_MANUAL;
    cr.state = GatewayCommandState::GSTATE_REJECTED;
    strncpy(cr.rejectionReason, "PRODUCTION_RELAY_PROHIBITED", sizeof(cr.rejectionReason) - 1U);
    ws.publishCommandResult(cr, snap);
    TEST_ASSERT_NOT_NULL(strstr(transport.getLastWsFrame(), "\"type\":\"command_result\""));
    TEST_ASSERT_NOT_NULL(strstr(transport.getLastWsFrame(), "\"cmd-2001\""));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_ws_auth_rejection_and_per_topic_authorization);
    RUN_TEST(test_ws_telemetry_aggregation_coalescing_sequence_and_null_timestamp);
    RUN_TEST(test_ws_max_clients_heartbeat_idle_timeout_and_slow_client_eviction);
    RUN_TEST(test_ws_rejects_direct_hardware_manipulation_and_broadcasts_command_results);
    return UNITY_END();
}
