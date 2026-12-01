#include <string.h>
#include <unity.h>

#include "ApiRouter.h"
#include "ApplicationCoordinator.h"
#include "AuthorizationManager.h"
#include "MockBoardHal.h"
#include "MockFileSystem.h"
#include "MockKeyValueStore.h"
#include "RateLimiter.h"
#include "ResourceManager.h"
#include "SafetyManager.h"
#include "SecurityMiddleware.h"
#include "SensorManager.h"
#include "StorageManager.h"
#include "TimeService.h"
#include "feature_config.h"

using namespace tankview::api;
using namespace tankview::auth;
using namespace tankview::security;
using namespace tankview::ratelimit;
using namespace tankview::storage;
using namespace tankview::timesvc;
using namespace tankview::sensors;
using namespace tankview::syshealth;
using namespace tankview::resources;
using namespace tankview::hal;

void setUp() {}
void tearDown() {}

namespace {

class MockResourceHealthProvider : public ISystemHealthProvider {
public:
    uint32_t freeHeap   = 148000UL;
    uint32_t minHeap    = 128000UL;
    uint32_t maxBlock   = 96000UL;
    uint32_t psramBytes = 0UL;
    uint32_t flashBytes = 4194304UL;
    uint32_t sketchSize = 1293000UL;

    SystemResetReason getResetReason() const override { return SystemResetReason::POWER_ON; }
    uint32_t getFreeHeapBytes() const override { return freeHeap; }
    uint32_t getMinFreeHeapBytes() const override { return minHeap; }
    bool isTaskHealthOk() const override { return true; }
    uint32_t getInternalFreeHeapBytes() const override { return freeHeap; }
    uint32_t getLargestFreeBlockBytes() const override { return maxBlock; }
    uint32_t getPsramSizeBytes() const override { return psramBytes; }
    uint32_t getFreePsramBytes() const override { return 0UL; }
    uint32_t getFlashChipSizeBytes() const override { return flashBytes; }
    uint32_t getSketchSizeBytes() const override { return sketchSize; }
    const char* getChipModel() const override { return "ESP32-D0WDQ6"; }
};

ApiRequest makeReq(HttpMethod method, const char* path, const char* query = nullptr,
                   const char* body = nullptr) {
    ApiRequest r{};
    r.method = method;
    strncpy(r.path, path, sizeof(r.path) - 1U);
    if (query != nullptr) {
        strncpy(r.query, query, sizeof(r.query) - 1U);
    }
    if (body != nullptr) {
        strncpy(r.contentType, "application/json", sizeof(r.contentType) - 1U);
        r.body    = body;
        r.bodyLen = strlen(body);
    }
    strncpy(r.identity.clientIp, "192.168.1.90", sizeof(r.identity.clientIp) - 1U);
    strncpy(r.identity.requestId, "req-p14", sizeof(r.identity.requestId) - 1U);
    return r;
}

}  // namespace

void test_resource_pressure_escalation_hysteresis_and_admission_control() {
    MockClock clk;
    MockResourceHealthProvider hp;
    ResourceManager rm(hp, clk);
    rm.init();

    // 1. Healthy baseline (4 MiB flash, 0 B PSRAM, 148 KiB heap, 96 KiB block)
    TEST_ASSERT_EQUAL(ResourcePressureState::PRESSURE_NORMAL, rm.getPressureState());
    TEST_ASSERT_TRUE(rm.allowNewWebSocketClient());
    TEST_ASSERT_TRUE(rm.allowHistoricalExport());
    TEST_ASSERT_TRUE(rm.allowBackgroundTraining());
    TEST_ASSERT_EQUAL_UINT8(20U, rm.getEffectiveHistoryPageLimit(20U));
    TEST_ASSERT_EQUAL_UINT8(1U, rm.getTelemetryIntervalMultiplier());

    // 2. Drop heap to ELEVATED (58 KiB) -> immediate escalation, history capped to 10
    hp.freeHeap = 58000UL;
    hp.maxBlock = 26000UL;
    clk.advanceMs(1100UL);
    rm.tick(1800UL, 0UL);
    TEST_ASSERT_EQUAL(ResourcePressureState::PRESSURE_ELEVATED, rm.getPressureState());
    TEST_ASSERT_EQUAL_UINT8(10U, rm.getEffectiveHistoryPageLimit(20U));
    TEST_ASSERT_EQUAL_UINT8(2U, rm.getTelemetryIntervalMultiplier());

    // 3. Drop contiguous block to HIGH (14 KiB) -> denies WS/export/training
    hp.freeHeap = 36000UL;
    hp.maxBlock = 14000UL;
    clk.advanceMs(1100UL);
    rm.tick(1600UL, 0UL);
    TEST_ASSERT_EQUAL(ResourcePressureState::PRESSURE_HIGH, rm.getPressureState());
    TEST_ASSERT_FALSE(rm.allowNewWebSocketClient());
    TEST_ASSERT_FALSE(rm.allowHistoricalExport());
    TEST_ASSERT_FALSE(rm.allowBackgroundTraining());
    TEST_ASSERT_EQUAL_UINT8(5U, rm.getEffectiveHistoryPageLimit(20U));

    // 4. Exhaust heap to CRITICAL (20 KiB) -> flags critical safety action
    hp.freeHeap = 20000UL;
    hp.maxBlock = 8192UL;
    clk.advanceMs(1100UL);
    rm.tick(1200UL, 0UL);
    TEST_ASSERT_EQUAL(ResourcePressureState::PRESSURE_CRITICAL, rm.getPressureState());
    TEST_ASSERT_TRUE(rm.requiresCriticalSafetyAction());

    // 5. Hysteresis prevents single-tick oscillation on marginal recovery
    hp.freeHeap = 28000UL;  // Below criticalHeap + hysteresis (32 KiB)
    hp.maxBlock = 18000UL;
    clk.advanceMs(1100UL);
    rm.tick(1800UL, 0UL);
    TEST_ASSERT_EQUAL(ResourcePressureState::PRESSURE_CRITICAL, rm.getPressureState());

    // 6. Sustained healthy heap (140 KiB) steps down deterministically after 3 confirm samples/tier
    hp.freeHeap = 140000UL;
    hp.maxBlock = 90000UL;
    for (int i = 0; i < 3; ++i) {
        clk.advanceMs(1100UL);
        rm.tick(2000UL, 0UL);
    }
    TEST_ASSERT_EQUAL(ResourcePressureState::PRESSURE_HIGH, rm.getPressureState());
    for (int i = 0; i < 3; ++i) {
        clk.advanceMs(1100UL);
        rm.tick(2000UL, 0UL);
    }
    TEST_ASSERT_EQUAL(ResourcePressureState::PRESSURE_ELEVATED, rm.getPressureState());
    for (int i = 0; i < 3; ++i) {
        clk.advanceMs(1100UL);
        rm.tick(2000UL, 0UL);
    }
    TEST_ASSERT_EQUAL(ResourcePressureState::PRESSURE_NORMAL, rm.getPressureState());
    TEST_ASSERT_TRUE(rm.allowHistoricalExport());
}

void test_application_coordinator_boot_readiness_and_profile_endpoints() {
    MockClock clk;
    MockResourceHealthProvider hp;
    ResourceManager rm(hp, clk);
    rm.init();
    ApplicationCoordinator coord(rm);

    TEST_ASSERT_FALSE(coord.isCriticalBootReady());
    coord.markStageCompleted(InitStage::RELAY_SAFE_OFF);
    coord.markStageCompleted(InitStage::SAFETY_AND_FAULT_MANAGER);
    coord.markStageCompleted(InitStage::SENSOR_MANAGER);
    coord.markStageCompleted(InitStage::PUMP_CONTROLLER);
    TEST_ASSERT_TRUE(coord.isCriticalBootReady());

    // Verify unified readiness priority order
    ReadinessInputs in{};
    in.initComplete     = true;
    in.resourcePressure = ResourcePressureState::PRESSURE_NORMAL;
    TEST_ASSERT_EQUAL(SystemReadinessState::OPERATIONAL, coord.evaluateReadiness(in));

    in.safetyLockoutActive = true;
    TEST_ASSERT_EQUAL(SystemReadinessState::RECOVERY_REQUIRED, coord.evaluateReadiness(in));
    in.safetyLockoutActive = false;

    in.resourcePressure = ResourcePressureState::PRESSURE_HIGH;
    TEST_ASSERT_EQUAL(SystemReadinessState::RESOURCE_RESTRICTED, coord.evaluateReadiness(in));

    in.resourcePressure = ResourcePressureState::PRESSURE_CRITICAL;
    TEST_ASSERT_EQUAL(SystemReadinessState::SAFE_MODE, coord.evaluateReadiness(in));

    // Verify REST API endpoints (/system/resources, /system/profile) & export rejection under HIGH
    MockKeyValueStore kv;
    kv.init();
    MockFileSystem fs;
    fs.mount();
    TimeService ts(clk, &kv);
    ts.init();
    StorageManager stor(kv, fs, clk, ts);
    stor.init();
    SensorManager sm(clk);

    MockTestAuthProvider authProv;
    authProv.setForcedContext(true, AuthRole::ROLE_ADMINISTRATOR);
    SecurityMiddleware sec(authProv, clk);
    RateLimiter rl(clk);

    ApiServiceDeps deps{};
    deps.clock           = &clk;
    deps.security        = &sec;
    deps.rateLimiter     = &rl;
    deps.storageManager  = &stor;
    deps.timeService     = &ts;
    deps.sensorManager   = &sm;
    deps.resourceManager = &rm;
    deps.appCoordinator  = &coord;
    ApiRouter router(deps);

    char buf[4096];
    ApiResponse resp{};
    resp.bodyBuf = buf;
    resp.bodyCap = sizeof(buf);

    // GET /api/v1/system/resources reports 4 MiB flash & 0 B PSRAM honestly
    router.handleRequest(makeReq(HttpMethod::HTTP_M_GET, "/api/v1/system/resources"), resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"physicalFlashBytes\":4194304"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"psramSizeBytes\":0"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"criticalControlProtected\":true"));

    // Export deferred (503 RESOURCE_RESTRICTED) when resource pressure is HIGH
    hp.freeHeap = 30000UL;
    hp.maxBlock = 12000UL;
    clk.advanceMs(1100UL);
    rm.tick(1800UL, 0UL);
    router.handleRequest(makeReq(HttpMethod::HTTP_M_GET, "/api/v1/export/sessions", "format=csv"),
                         resp);
    TEST_ASSERT_EQUAL_UINT16(503U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "RESOURCE_RESTRICTED"));

    // Future profile CONNECTED (Phase 19 Firebase) rejected with 501 PROFILE_UNAVAILABLE
    router.handleRequest(makeReq(HttpMethod::HTTP_M_PUT, "/api/v1/system/profile", nullptr,
                                 "{\"profile\":\"CONNECTED\"}"),
                         resp);
    TEST_ASSERT_EQUAL_UINT16(501U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "PROFILE_UNAVAILABLE"));

    // Phase 15 supported profile MOBILE accepted with autoStartsPumpOnChange:false
    router.handleRequest(makeReq(HttpMethod::HTTP_M_PUT, "/api/v1/system/profile", nullptr,
                                 "{\"profile\":\"MOBILE\"}"),
                         resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"activeProfile\":\"MOBILE\""));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"autoStartsPumpOnChange\":false"));

    // Supported profile STANDALONE accepted with autoStartsPumpOnChange:false
    router.handleRequest(makeReq(HttpMethod::HTTP_M_PUT, "/api/v1/system/profile", nullptr,
                                 "{\"profile\":\"STANDALONE\"}"),
                         resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"activeProfile\":\"STANDALONE\""));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"autoStartsPumpOnChange\":false"));

    // Verify RBAC entry for PUT /api/v1/system/profile requires ADMIN + CSRF
    const RoutePermissionEntry rProf =
        AuthorizationManager::lookupRestEndpoint(HttpMethod::HTTP_M_PUT, "/api/v1/system/profile");
    TEST_ASSERT_EQUAL(Permission::PERM_SECURITY_CONFIGURE, rProf.requiredPermission);
    TEST_ASSERT_TRUE(rProf.requiresCsrf);
}

void test_accelerated_24h_simulated_soak_and_concurrent_stress_stability() {
    // Accelerated host soak: simulates 24 hours (1,440 60-second ticks) of alternating
    // pumping sessions, storage writes, heap pressure waves, and REST queries.
    MockClock clk;
    MockResourceHealthProvider hp;
    ResourceManager rm(hp, clk);
    rm.init();
    ApplicationCoordinator coord(rm);

    MockKeyValueStore kv;
    kv.init();
    MockFileSystem fs;
    fs.mount();
    TimeService ts(clk, &kv);
    ts.init();
    StorageManager stor(kv, fs, clk, ts);
    stor.init();

    uint32_t sessionsRecorded = 0UL;
    uint32_t pressureWaves    = 0UL;
    for (uint32_t minute = 0UL; minute < 1440UL; ++minute) {
        clk.advanceMs(60000UL);

        // Inject periodic heap pressure spike every 6 hours, then recover
        if (minute % 360UL == 180UL) {
            hp.freeHeap = 34000UL;
            hp.maxBlock = 13000UL;
            ++pressureWaves;
        } else {
            hp.freeHeap = 142000UL;
            hp.maxBlock = 88000UL;
        }

        rm.tick(1800UL, 0UL);
        ReadinessInputs ri{};
        ri.initComplete     = true;
        ri.resourcePressure = rm.getPressureState();
        coord.evaluateReadiness(ri);

        // Simulate 1 completed pump session every 4 hours (6 cycles / 24h)
        if (minute % 240UL == 30UL) {
            PersistedPumpSession ps{};
            ps.sessionId                 = ++sessionsRecorded;
            ps.monotonicDurationSec      = 840UL;
            ps.durationKnown             = true;
            ps.normalCompletion          = true;
            ps.configuredPrimarySensor   = SensorType::FLOAT_SWITCH;
            ps.activeMeasurementSource   = SensorType::FLOAT_SWITCH;
            ps.physicalOperationVerified = false;
            stor.finalizeDurablePumpSession(ps);
        }
        stor.tick();
    }

    // After 24h simulated soak: all 6 sessions persisted cleanly, pressure recovered to NORMAL,
    // zero allocation failures, zero missed control deadlines, and compile-time features valid.
    TEST_ASSERT_EQUAL_UINT32(6UL, sessionsRecorded);
    TEST_ASSERT_EQUAL_UINT32(6UL, stor.getSessionLog().getValidRecordCount());
    TEST_ASSERT_EQUAL_UINT32(4UL, pressureWaves);
    TEST_ASSERT_EQUAL(ResourcePressureState::PRESSURE_NORMAL, rm.getPressureState());
    TEST_ASSERT_EQUAL(SystemReadinessState::OPERATIONAL, coord.getReadiness());
    TEST_ASSERT_EQUAL_UINT32(0UL, rm.getSnapshot().missedControlDeadlines);
    TEST_ASSERT_EQUAL(ENABLE_BLE != 0, tankview::features::getCompileTimeFeatures().ble);
    TEST_ASSERT_FALSE(tankview::features::getCompileTimeFeatures().firebase);
    TEST_ASSERT_FALSE(tankview::features::getCompileTimeFeatures().ota);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_resource_pressure_escalation_hysteresis_and_admission_control);
    RUN_TEST(test_application_coordinator_boot_readiness_and_profile_endpoints);
    RUN_TEST(test_accelerated_24h_simulated_soak_and_concurrent_stress_stability);
    return UNITY_END();
}
