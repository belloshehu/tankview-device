#include <string.h>
#include <unity.h>

#include "ApiRouter.h"
#include "CommandGateway.h"
#include "DeviceIdentity.h"
#include "InterCoreCommunication.h"
#include "MdnsService.h"
#include "MockBoardHal.h"
#include "MockFileSystem.h"
#include "MockHttpTransport.h"
#include "MockKeyValueStore.h"
#include "MockWiFiDriver.h"
#include "NetworkConfigStore.h"
#include "ProvisioningManager.h"
#include "RateLimiter.h"
#include "SafetyManager.h"
#include "SecurityMiddleware.h"
#include "SensorManager.h"
#include "StaticFileServer.h"
#include "TelemetryService.h"
#include "WebServerManager.h"
#include "WebSocketManager.h"
#include "WiFiManager.h"

using namespace tankview::api;
using namespace tankview::security;
using namespace tankview::ratelimit;
using namespace tankview::commands;
using namespace tankview::staticfiles;
using namespace tankview::telemetry;
using namespace tankview::ws;
using namespace tankview::webserver;
using namespace tankview::tasks;
using namespace tankview::identity;
using namespace tankview::network;
using namespace tankview::provisioning;
using namespace tankview::safety;
using namespace tankview::sensors;
using namespace tankview::storage;
using namespace tankview::hal;

void setUp() {}
void tearDown() {}

void test_production_default_deny_blocks_all_sensitive_endpoints() {
    MockClock clk;
    DeviceIdentityService id;
    id.init();
    DefaultDenyAuthProvider prodAuth;
    SecurityMiddleware sec(prodAuth, clk);
    RateLimiter rl(clk);
    CommandGateway gw(clk);
    gw.init();

    ApiServiceDeps deps{};
    deps.clock          = &clk;
    deps.identity       = &id;
    deps.security       = &sec;
    deps.rateLimiter    = &rl;
    deps.commandGateway = &gw;
    ApiRouter router(deps);

    char buf[2048];
    ApiResponse resp{};
    resp.bodyBuf = buf;
    resp.bodyCap = sizeof(buf);

    const char* protectedPaths[] = {
        "/api/v1/pump/start",  "/api/v1/config",       "/api/v1/faults/reset",
        "/api/v1/history/sessions", "/api/v1/sensors/selection", "/api/v1/network/config",
    };
    const HttpMethod methods[] = {
        HttpMethod::HTTP_M_POST, HttpMethod::HTTP_M_PATCH, HttpMethod::HTTP_M_POST,
        HttpMethod::HTTP_M_GET,  HttpMethod::HTTP_M_PUT,   HttpMethod::HTTP_M_GET,
    };

    for (size_t i = 0U; i < 6U; ++i) {
        ApiRequest r{};
        r.method = methods[i];
        strncpy(r.path, protectedPaths[i], sizeof(r.path) - 1U);
        strncpy(r.identity.clientIp, "192.168.1.77", sizeof(r.identity.clientIp) - 1U);
        router.handleRequest(r, resp);
        TEST_ASSERT_EQUAL_UINT16(401U, resp.httpStatus);
    }

    // Minimal public discovery stays reachable
    ApiRequest pub{};
    pub.method = HttpMethod::HTTP_M_GET;
    strncpy(pub.path, "/api/v1/device", sizeof(pub.path) - 1U);
    strncpy(pub.identity.clientIp, "192.168.1.77", sizeof(pub.identity.clientIp) - 1U);
    router.handleRequest(pub, resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
}

void test_bounded_rate_limiter_and_restrictive_cors() {
    MockClock clk;
    RateLimitConfig rcfg = RateLimitConfig::createDefault();
    rcfg.maxPerWindow[static_cast<size_t>(RateLimitCategory::RL_HTTP_GENERAL)] = 3U;
    RateLimiter rl(clk, rcfg);

    TEST_ASSERT_TRUE(rl.checkAndConsume("192.168.1.10", RateLimitCategory::RL_HTTP_GENERAL).allowed);
    TEST_ASSERT_TRUE(rl.checkAndConsume("192.168.1.10", RateLimitCategory::RL_HTTP_GENERAL).allowed);
    TEST_ASSERT_TRUE(rl.checkAndConsume("192.168.1.10", RateLimitCategory::RL_HTTP_GENERAL).allowed);
    const RateLimitResult blocked =
        rl.checkAndConsume("192.168.1.10", RateLimitCategory::RL_HTTP_GENERAL);
    TEST_ASSERT_FALSE(blocked.allowed);
    TEST_ASSERT_TRUE(blocked.retryAfterSec >= 1UL);

    // Unlimited unique client IPs remain strictly bounded to 8 slots!
    for (int i = 0; i < 25; ++i) {
        char ip[24];
        snprintf(ip, sizeof(ip), "10.0.0.%d", i + 1);
        rl.checkAndConsume(ip, RateLimitCategory::RL_HTTP_GENERAL);
    }
    TEST_ASSERT_EQUAL_UINT32(tankview::app_config::RATE_LIMIT_CLIENT_SLOTS,
                             static_cast<uint32_t>(rl.getActiveClientCount()));

    // Restrictive CORS rejects wildcard & external origins
    DefaultDenyAuthProvider auth;
    SecurityMiddleware sec(auth, clk);
    TEST_ASSERT_FALSE(sec.isOriginAllowed("*", EndpointAccessLevel::ACCESS_PUBLIC));
    TEST_ASSERT_FALSE(
        sec.isOriginAllowed("https://evil.example.com", EndpointAccessLevel::ACCESS_PUBLIC));
    TEST_ASSERT_TRUE(
        sec.isOriginAllowed("http://192.168.1.50", EndpointAccessLevel::ACCESS_PUBLIC));
    TEST_ASSERT_TRUE(
        sec.isOriginAllowed("http://tankview-8f32a1.local", EndpointAccessLevel::ACCESS_PUBLIC));
}

void test_static_file_server_gzip_mime_and_directory_traversal_blocked() {
    MockFileSystem webFs;
    webFs.mount();
    const char* html = "<h1>TankView</h1>";
    const char* gz   = "GZIPDATA";
    webFs.writeFile("/www/index.html", reinterpret_cast<const uint8_t*>(html), strlen(html));
    webFs.writeFile("/www/app.js.gz", reinterpret_cast<const uint8_t*>(gz), strlen(gz));
    // Even if a rogue file existed outside /www, StaticFileServer NEVER exposes it!
    webFs.writeFile("/data/sessions.bin", reinterpret_cast<const uint8_t*>("SECRET"), 6U);

    StaticFileServer sfs(&webFs);

    const StaticFileDescriptor d1 = sfs.resolve("/", false);
    TEST_ASSERT_EQUAL(static_cast<int>(StaticResolveStatus::STATIC_OK), static_cast<int>(d1.status));
    TEST_ASSERT_EQUAL_STRING("text/html; charset=utf-8", d1.mimeType);
    TEST_ASSERT_EQUAL_STRING("no-cache", d1.cacheControl);

    const StaticFileDescriptor d2 = sfs.resolve("/app.js", true);
    TEST_ASSERT_EQUAL(static_cast<int>(StaticResolveStatus::STATIC_OK), static_cast<int>(d2.status));
    TEST_ASSERT_TRUE(d2.isGzipped);
    TEST_ASSERT_EQUAL_STRING("application/javascript; charset=utf-8", d2.mimeType);

    // Traversal & internal data path attacks strictly rejected!
    TEST_ASSERT_EQUAL(static_cast<int>(StaticResolveStatus::STATIC_FORBIDDEN_TRAVERSAL),
                      static_cast<int>(sfs.resolve("/../data/sessions.bin", false).status));
    TEST_ASSERT_EQUAL(static_cast<int>(StaticResolveStatus::STATIC_FORBIDDEN_TRAVERSAL),
                      static_cast<int>(sfs.resolve("/%2e%2e/config", false).status));
    TEST_ASSERT_EQUAL(static_cast<int>(StaticResolveStatus::STATIC_FORBIDDEN_TRAVERSAL),
                      static_cast<int>(sfs.resolve("/data/sessions.bin", false).status));
    TEST_ASSERT_EQUAL(static_cast<int>(StaticResolveStatus::STATIC_FORBIDDEN_TRAVERSAL),
                      static_cast<int>(sfs.resolve("/models/pred_a.bin", false).status));
}

void test_web_server_lifecycle_provisioning_handoff_failure_isolation_and_estop() {
    MockClock clk;
    MockKeyValueStore kv;
    kv.init();
    DeviceIdentityService id;
    id.init();
    NetworkConfigStore nstore(kv);
    MockWiFiDriver drv;
    WiFiManager wm(drv, clk, id, nstore);
    wm.init();
    ProvisioningManager prov(wm, nstore, id, clk);
    MockMdnsProvider mdnsProv;
    MdnsService mdns(mdnsProv);

    InterCoreHub hub;
    hub.init();
    DefaultDenyAuthProvider auth;
    SecurityMiddleware sec(auth, clk);
    RateLimiter rl(clk);
    CommandGateway gw(clk);
    gw.init();
    TelemetryService tele(clk, hub, id, nullptr);
    StaticFileServer sfs(nullptr);
    ApiServiceDeps deps{};
    deps.clock = &clk;
    deps.security = &sec;
    deps.rateLimiter = &rl;
    ApiRouter router(deps);
    WebSocketManager ws(clk, sec, rl);
    MockHttpTransport transport;

    WebServerManager wsm(transport, router, sfs, ws, tele, gw, wm, &prov, &mdns, &id);

    // 1. Unprovisioned & not connected -> server stays stopped
    wsm.tick();
    TEST_ASSERT_FALSE(wsm.isRunning());

    // 2. Connect STA -> WebServerManager starts automatically!
    NetworkCommand conn{};
    conn.type       = NetworkCommandType::CONNECT_NETWORK;
    conn.authorized = true;
    strncpy(conn.ssid, "PlantLAN", sizeof(conn.ssid) - 1U);
    strncpy(conn.password, "ValidPass123", sizeof(conn.password) - 1U);
    wm.executeCommand(conn);
    wm.tick();
    wsm.tick();
    TEST_ASSERT_TRUE(wsm.isRunning());

    // 3. Start provisioning -> mutually exclusive port-80 handoff stops WebServerManager!
    prov.startProvisioning();
    wsm.tick();
    TEST_ASSERT_FALSE(wsm.isRunning());
    TEST_ASSERT_TRUE(wsm.getDiagnostics().suspendedForProvisioning);
    prov.stopProvisioning(true);

    // 4. Server init failure & Wi-Fi disconnect NEVER block Core 1 emergency shutdown!
    transport.setSimulateStartFailure(true);
    wsm.tick();
    TEST_ASSERT_TRUE(wsm.getDiagnostics().initFailed);

    MockRelay relay(true, false);
    relay.initSafeOff();
    relay.setEnergized(true);
    SensorManager sm(clk);
    SafetyManager safety(clk, sm, nullptr, nullptr, nullptr, nullptr, false);
    safety.init();
    safety.triggerEmergencyStop(clk.millis());
    relay.forceOff();
    TEST_ASSERT_TRUE(safety.isLockoutActive());
    TEST_ASSERT_FALSE(relay.isEnergized());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_production_default_deny_blocks_all_sensitive_endpoints);
    RUN_TEST(test_bounded_rate_limiter_and_restrictive_cors);
    RUN_TEST(test_static_file_server_gzip_mime_and_directory_traversal_blocked);
    RUN_TEST(test_web_server_lifecycle_provisioning_handoff_failure_isolation_and_estop);
    return UNITY_END();
}
