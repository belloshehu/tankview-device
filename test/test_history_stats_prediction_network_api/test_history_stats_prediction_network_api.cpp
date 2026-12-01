#include <string.h>
#include <unity.h>

#include "ApiRouter.h"
#include "CommandGateway.h"
#include "DeviceIdentity.h"
#include "MockBoardHal.h"
#include "MockFileSystem.h"
#include "MockKeyValueStore.h"
#include "MockWiFiDriver.h"
#include "NetworkConfigStore.h"
#include "PredictionEngine.h"
#include "RateLimiter.h"
#include "SecurityMiddleware.h"
#include "SensorManager.h"
#include "StorageManager.h"
#include "TimeService.h"
#include "WiFiManager.h"

using namespace tankview::api;
using namespace tankview::security;
using namespace tankview::ratelimit;
using namespace tankview::commands;
using namespace tankview::storage;
using namespace tankview::timesvc;
using namespace tankview::prediction;
using namespace tankview::sensors;
using namespace tankview::identity;
using namespace tankview::network;
using namespace tankview::hal;

void setUp() {}
void tearDown() {}

namespace {
ApiRequest makeGet(const char* path, const char* query = nullptr) {
    ApiRequest r{};
    r.method = HttpMethod::HTTP_M_GET;
    strncpy(r.path, path, sizeof(r.path) - 1U);
    if (query != nullptr) {
        strncpy(r.query, query, sizeof(r.query) - 1U);
    }
    strncpy(r.identity.clientIp, "192.168.1.52", sizeof(r.identity.clientIp) - 1U);
    strncpy(r.identity.requestId, "req-data", sizeof(r.identity.requestId) - 1U);
    return r;
}
}  // namespace

void test_history_cursor_pagination_and_missing_wall_clock_timestamps() {
    MockClock clk;
    MockKeyValueStore kv;
    kv.init();
    MockFileSystem fs;
    fs.mount();
    TimeService ts(clk, &kv);
    ts.init();
    StorageManager stor(kv, fs, clk, ts);
    stor.init();

    // Write 6 float transition records while wall clock is UNSYNCHRONIZED
    for (int i = 0; i < 6; ++i) {
        PersistedFloatTransitionRecord ft{};
        ft.previousState    = (i % 2 == 0);
        ft.newState         = (i % 2 != 0);
        ft.measurementValid = true;
        stor.enqueueFloatTransition(ft, 1U, 1U, false);
        clk.advanceMs(1000UL);
    }
    stor.flushPendingWrites();

    MockTestAuthProvider authProv;
    authProv.setForcedContext(true, AuthRole::ROLE_VIEWER);
    SecurityMiddleware sec(authProv, clk);
    RateLimiter rl(clk);

    ApiServiceDeps deps{};
    deps.clock          = &clk;
    deps.security       = &sec;
    deps.rateLimiter    = &rl;
    deps.storageManager = &stor;
    deps.timeService    = &ts;
    ApiRouter router(deps);

    char buf[4096];
    ApiResponse resp{};
    resp.bodyBuf = buf;
    resp.bodyCap = sizeof(buf);

    // Oversized limit (> 20) rejected -> 422
    router.handleRequest(makeGet("/api/v1/history/float-transitions", "limit=100"), resp);
    TEST_ASSERT_EQUAL_UINT16(422U, resp.httpStatus);

    // Page 1 (limit=2, cursor=0) -> hasMore=true, nextCursor=2, timestamp:null
    router.handleRequest(makeGet("/api/v1/history/float-transitions", "limit=2&cursor=0"), resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"returned\":2"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"hasMore\":true"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"nextCursor\":2"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"timestamp\":null"));
}

void test_statistics_calendar_unsynced_rejected_and_float_no_fabricated_volume() {
    MockClock clk;
    MockKeyValueStore kv;
    kv.init();
    MockFileSystem fs;
    fs.mount();
    TimeService ts(clk, &kv);
    ts.init();
    StorageManager stor(kv, fs, clk, ts);
    stor.init();
    SensorManager sm(clk);  // Factory default FLOAT_SWITCH

    MockTestAuthProvider authProv;
    authProv.setForcedContext(true, AuthRole::ROLE_VIEWER);
    SecurityMiddleware sec(authProv, clk);
    RateLimiter rl(clk);

    ApiServiceDeps deps{};
    deps.clock          = &clk;
    deps.security       = &sec;
    deps.rateLimiter    = &rl;
    deps.storageManager = &stor;
    deps.timeService    = &ts;
    deps.sensorManager  = &sm;
    ApiRouter router(deps);

    char buf[2048];
    ApiResponse resp{};
    resp.bodyBuf = buf;
    resp.bodyCap = sizeof(buf);

    // Daily calendar window rejected when unsynced -> 422
    router.handleRequest(makeGet("/api/v1/statistics", "window=daily"), resp);
    TEST_ASSERT_EQUAL_UINT16(422U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"WALL_CLOCK_UNSYNCHRONIZED\""));

    // Lifetime water stats for float switch report null volume (never fabricated)
    router.handleRequest(makeGet("/api/v1/statistics/water"), resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"volumetricStatsAvailable\":false"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"observedNetDepletionLiters\":null"));

    // Sync wall clock -> daily window now accepted!
    ts.setWallClockEpoch(1760000000ULL, TimeSource::NTP_FUTURE);
    router.handleRequest(makeGet("/api/v1/statistics", "window=daily"), resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
}

void test_predictions_unavailable_nulls_and_reset_confirmation() {
    MockClock clk;
    PredictionEngine pe(clk);
    pe.init(PredictionEngineConfig::createProductionDefault());

    MockTestAuthProvider authProv;
    authProv.setForcedContext(true, AuthRole::ROLE_ADMINISTRATOR);
    SecurityMiddleware sec(authProv, clk);
    RateLimiter rl(clk);
    CommandGateway gw(clk);
    gw.init();

    ApiServiceDeps deps{};
    deps.clock            = &clk;
    deps.security         = &sec;
    deps.rateLimiter      = &rl;
    deps.commandGateway   = &gw;
    deps.predictionEngine = &pe;
    ApiRouter router(deps);

    char buf[2048];
    ApiResponse resp{};
    resp.bodyBuf = buf;
    resp.bodyCap = sizeof(buf);

    router.handleRequest(makeGet("/api/v1/predictions"), resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"physicalPredictivePumpingEnabled\":false"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"estimatedWaterLevelPct\":null"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"confidenceLevel\":\"UNAVAILABLE\""));

    // Reset without confirmed=true rejected -> 422
    ApiRequest badReset = makeGet("/api/v1/predictions/reset");
    badReset.method     = HttpMethod::HTTP_M_POST;
    strncpy(badReset.contentType, "application/json", sizeof(badReset.contentType) - 1U);
    badReset.body    = "{}";
    badReset.bodyLen = 2U;
    router.handleRequest(badReset, resp);
    TEST_ASSERT_EQUAL_UINT16(422U, resp.httpStatus);

    // Reset with confirmed=true -> 202
    badReset.body    = "{\"confirmed\":true}";
    badReset.bodyLen = strlen(badReset.body);
    router.handleRequest(badReset, resp);
    TEST_ASSERT_EQUAL_UINT16(202U, resp.httpStatus);
}

void test_network_endpoints_redact_passwords_and_system_never_fabricates_cpu() {
    MockClock clk;
    MockKeyValueStore kv;
    kv.init();
    DeviceIdentityService id;
    id.init();
    NetworkConfigStore nstore(kv);
    MockWiFiDriver drv;
    WiFiManager wm(drv, clk, id, nstore);
    wm.init();

    NetworkCommand nc{};
    nc.type       = NetworkCommandType::CONNECT_NETWORK;
    nc.authorized = true;
    strncpy(nc.ssid, "PlantWiFi", sizeof(nc.ssid) - 1U);
    strncpy(nc.password, "TopSecretPass99!", sizeof(nc.password) - 1U);
    wm.executeCommand(nc);
    wm.tick();

    MockTestAuthProvider authProv;
    authProv.setForcedContext(true, AuthRole::ROLE_ADMINISTRATOR);
    SecurityMiddleware sec(authProv, clk);
    RateLimiter rl(clk);

    ApiServiceDeps deps{};
    deps.clock       = &clk;
    deps.security    = &sec;
    deps.rateLimiter = &rl;
    deps.wifiManager = &wm;
    ApiRouter router(deps);

    char buf[2048];
    ApiResponse resp{};
    resp.bodyBuf = buf;
    resp.bodyCap = sizeof(buf);

    router.handleRequest(makeGet("/api/v1/network/config"), resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"configuredSsid\":\"PlantWiFi\""));
    TEST_ASSERT_NULL(strstr(buf, "TopSecretPass99!"));

    router.handleRequest(makeGet("/api/v1/network/status"), resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NULL(strstr(buf, "TopSecretPass99!"));

    router.handleRequest(makeGet("/api/v1/system/health"), resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"cpuUtilizationSupported\":false"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"cpuUtilizationPct\":null"));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_history_cursor_pagination_and_missing_wall_clock_timestamps);
    RUN_TEST(test_statistics_calendar_unsynced_rejected_and_float_no_fabricated_volume);
    RUN_TEST(test_predictions_unavailable_nulls_and_reset_confirmation);
    RUN_TEST(test_network_endpoints_redact_passwords_and_system_never_fabricates_cpu);
    return UNITY_END();
}
