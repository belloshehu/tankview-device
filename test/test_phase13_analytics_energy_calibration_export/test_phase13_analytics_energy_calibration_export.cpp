#include <string.h>
#include <unity.h>

#include "ApiRouter.h"
#include "AuthorizationManager.h"
#include "DeviceIdentity.h"
#include "EnergyEstimator.h"
#include "MockBoardHal.h"
#include "MockFileSystem.h"
#include "MockKeyValueStore.h"
#include "RateLimiter.h"
#include "SecurityMiddleware.h"
#include "SensorManager.h"
#include "StorageManager.h"
#include "TimeService.h"

using namespace tankview::api;
using namespace tankview::auth;
using namespace tankview::security;
using namespace tankview::ratelimit;
using namespace tankview::storage;
using namespace tankview::timesvc;
using namespace tankview::sensors;
using namespace tankview::stats;
using namespace tankview::hal;

void setUp() {}
void tearDown() {}

namespace {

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
    strncpy(r.identity.clientIp, "192.168.1.77", sizeof(r.identity.clientIp) - 1U);
    strncpy(r.identity.requestId, "req-p13", sizeof(r.identity.requestId) - 1U);
    return r;
}

}  // namespace

void test_energy_estimator_kw_hp_ngn_and_validation() {
    // 1. Default config has 0 power, NGN currency, zero hardcoded tariff
    EnergyEstimationConfig cfg = EnergyEstimationConfig::createDefault();
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, cfg.ratedInputPowerKw);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, cfg.electricityTariff);
    TEST_ASSERT_EQUAL_STRING("NGN", cfg.currencyCode);

    EnergyEstimateResult r0 = EnergyEstimator::estimate(cfg, 3600ULL, false);
    TEST_ASSERT_FALSE(r0.energyValid);
    TEST_ASSERT_FALSE(r0.costValid);
    TEST_ASSERT_EQUAL(EnergyEstimationMethod::UNCONFIGURED, r0.method);

    // 2. Rated electrical kW preferred (1.5 kW * 1.0 h = 1.5 kWh), no tariff -> energy yes, cost no
    cfg.ratedInputPowerKw = 1.5f;
    const char* reason    = nullptr;
    TEST_ASSERT_TRUE(EnergyEstimator::validateConfig(cfg, reason));

    EnergyEstimateResult r1 = EnergyEstimator::estimate(cfg, 3600ULL, false);
    TEST_ASSERT_TRUE(r1.energyValid);
    TEST_ASSERT_FALSE(r1.costValid);
    TEST_ASSERT_FALSE(r1.runtimeVerified);
    TEST_ASSERT_FLOAT_WITHIN(0.005f, 1.5f, r1.estimatedKwh);
    TEST_ASSERT_EQUAL(EnergyEstimationMethod::RATED_INPUT_POWER_KW, r1.method);

    // 3. With user-configured NGN tariff (e.g. 209.50 NGN/kWh) -> cost available
    cfg.electricityTariff   = 209.50f;
    EnergyEstimateResult r2 = EnergyEstimator::estimate(cfg, 3600ULL, true);
    TEST_ASSERT_TRUE(r2.energyValid);
    TEST_ASSERT_TRUE(r2.costValid);
    TEST_ASSERT_TRUE(r2.runtimeVerified);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 314.25f, r2.estimatedCost);

    // 4. Mechanical HP requires explicit efficiency (never silently assumed!)
    EnergyEstimationConfig hpBad = EnergyEstimationConfig::createDefault();
    hpBad.ratedHorsepower        = 1.0f;
    hpBad.motorEfficiency        = 0.0f;
    EnergyEstimateResult rHpMissingEff = EnergyEstimator::estimate(hpBad, 3600ULL, false);
    TEST_ASSERT_FALSE(rHpMissingEff.energyValid);
    TEST_ASSERT_NOT_NULL(rHpMissingEff.unavailableReason);

    // Out-of-range efficiency rejected by validateConfig
    hpBad.motorEfficiency = 0.05f;
    TEST_ASSERT_FALSE(EnergyEstimator::validateConfig(hpBad, reason));

    // Valid HP + efficiency (1.0 HP * 0.746 / 0.75 = 0.9947 kW)
    hpBad.motorEfficiency = 0.75f;
    TEST_ASSERT_TRUE(EnergyEstimator::validateConfig(hpBad, reason));
    EnergyEstimateResult rHp = EnergyEstimator::estimate(hpBad, 3600ULL, false);
    TEST_ASSERT_TRUE(rHp.energyValid);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.9947f, rHp.estimatedKwh);
    TEST_ASSERT_EQUAL(EnergyEstimationMethod::MECHANICAL_HP_WITH_EFFICIENCY, rHp.method);
}

void test_csv_formula_injection_sanitization() {
    char out[64] = {0};
    EnergyEstimator::sanitizeCsvCell("=CMD|' /C calc'!A0", out, sizeof(out));
    TEST_ASSERT_EQUAL_CHAR('"', out[0]);
    TEST_ASSERT_EQUAL_CHAR('\'', out[1]);

    EnergyEstimator::sanitizeCsvCell("+SUM(A1:A2)", out, sizeof(out));
    TEST_ASSERT_EQUAL_CHAR('"', out[0]);
    TEST_ASSERT_EQUAL_CHAR('\'', out[1]);

    EnergyEstimator::sanitizeCsvCell("-1+1", out, sizeof(out));
    TEST_ASSERT_EQUAL_CHAR('"', out[0]);
    TEST_ASSERT_EQUAL_CHAR('\'', out[1]);

    EnergyEstimator::sanitizeCsvCell("@RISK", out, sizeof(out));
    TEST_ASSERT_EQUAL_CHAR('"', out[0]);
    TEST_ASSERT_EQUAL_CHAR('\'', out[1]);

    EnergyEstimator::sanitizeCsvCell("safe_value", out, sizeof(out));
    TEST_ASSERT_EQUAL_STRING("safe_value", out);

    EnergyEstimator::sanitizeCsvCell("hello,world", out, sizeof(out));
    TEST_ASSERT_EQUAL_STRING("\"hello,world\"", out);
}

void test_analytics_summary_energy_and_export_endpoints() {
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

    // Seed 3 sessions: 2 completed (300s, 360s) + 1 interrupted (120s)
    const uint32_t durs[3] = {300UL, 360UL, 120UL};
    for (int i = 0; i < 3; ++i) {
        PersistedPumpSession ps{};
        ps.sessionId                 = static_cast<uint32_t>(i + 1);
        ps.monotonicDurationSec      = durs[i];
        ps.durationKnown             = true;
        ps.normalCompletion          = (i < 2);
        ps.interrupted               = (i == 2);
        ps.configuredPrimarySensor   = SensorType::FLOAT_SWITCH;
        ps.activeMeasurementSource   = SensorType::FLOAT_SWITCH;
        ps.physicalOperationVerified = false;
        stor.finalizeDurablePumpSession(ps);
        clk.advanceMs(1000UL);
    }
    stor.flushPendingWrites();

    MockTestAuthProvider authProv;
    authProv.setForcedContext(true, AuthRole::ROLE_ADMINISTRATOR);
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

    char buf[4096];
    ApiResponse resp{};
    resp.bodyBuf = buf;
    resp.bodyCap = sizeof(buf);

    // Configure energy estimation via PATCH /api/v1/energy/config
    const char* energyBody =
        "{\"ratedInputPowerKw\":1.2,\"electricityTariff\":200.0,\"currencyCode\":\"NGN\"}";
    router.handleRequest(makeReq(HttpMethod::HTTP_M_PATCH, "/api/v1/energy/config", nullptr,
                                 energyBody),
                         resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"currencyCode\":\"NGN\""));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"electricalSensingAvailable\":false"));

    // Query bounded analytics summary
    router.handleRequest(makeReq(HttpMethod::HTTP_M_GET, "/api/v1/analytics/summary"), resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"sessionsScanned\":3"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"completedSessions\":2"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"interruptedSessions\":1"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"totalCommandedRuntimeSec\":780"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"minFillingDurationSec\":300"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"maxFillingDurationSec\":360"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"volumetricDepletionAvailable\":false"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"energyAvailable\":true"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"costAvailable\":true"));

    // Paginated CSV export (limit <= 20 enforced)
    router.handleRequest(makeReq(HttpMethod::HTTP_M_GET, "/api/v1/export/sessions",
                                 "format=csv&limit=50"),
                         resp);
    TEST_ASSERT_EQUAL_UINT16(422U, resp.httpStatus);

    router.handleRequest(makeReq(HttpMethod::HTTP_M_GET, "/api/v1/export/sessions",
                                 "format=csv&limit=2&cursor=0"),
                         resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_EQUAL_STRING("text/csv; charset=utf-8", resp.contentType);
    TEST_ASSERT_NOT_NULL(strstr(buf, "# tankview_export,collection=PUMP_SESSION"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "sanitized=true"));
    TEST_ASSERT_NULL(strstr(buf, "password"));
}

void test_calibration_stability_preview_cancel_and_config_backup_rbac() {
    MockClock clk;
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
    deps.clock          = &clk;
    deps.security       = &sec;
    deps.rateLimiter    = &rl;
    deps.storageManager = &stor;
    deps.timeService    = &ts;
    deps.sensorManager  = &sm;
    ApiRouter router(deps);

    char buf[4096];
    ApiResponse resp{};
    resp.bodyBuf = buf;
    resp.bodyCap = sizeof(buf);

    // 1. Start HX710B calibration session
    router.handleRequest(makeReq(HttpMethod::HTTP_M_POST, "/api/v1/calibration/start", nullptr,
                                 "{\"sensorType\":\"PRESSURE_HX710\"}"),
                         resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"autoRestartsPump\":false"));

    // 2. Unstable sample rejected (spread > 5000) -> 422 UNSTABLE_CALIBRATION_SAMPLE
    router.handleRequest(makeReq(HttpMethod::HTTP_M_POST, "/api/v1/calibration/sample", nullptr,
                                 "{\"rawValue\":100000,\"referenceValue\":0.0,\"sampleSpread\":9500}"),
                         resp);
    TEST_ASSERT_EQUAL_UINT16(422U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "UNSTABLE_CALIBRATION_SAMPLE"));

    // 3. Stable ascending samples accepted -> preview valid
    router.handleRequest(makeReq(HttpMethod::HTTP_M_POST, "/api/v1/calibration/sample", nullptr,
                                 "{\"rawValue\":100000,\"referenceValue\":0.0,\"sampleSpread\":40}"),
                         resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    router.handleRequest(makeReq(HttpMethod::HTTP_M_POST, "/api/v1/calibration/sample", nullptr,
                                 "{\"rawValue\":250000,\"referenceValue\":2.0,\"sampleSpread\":55}"),
                         resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);

    router.handleRequest(makeReq(HttpMethod::HTTP_M_GET, "/api/v1/calibration/preview"), resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"previewValid\":true"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"previousCalibrationPreserved\":true"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"countsPerUnit\":75000.00"));

    // 4. Cancel preserves previous calibration
    router.handleRequest(makeReq(HttpMethod::HTTP_M_POST, "/api/v1/calibration/cancel"), resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"previousCalibrationPreserved\":true"));

    // 5. Sanitized config backup RBAC: ADMIN succeeds, VIEWER denied (403)
    router.handleRequest(makeReq(HttpMethod::HTTP_M_GET, "/api/v1/config/backup"), resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"sanitized\":true"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"importSupported\":false"));
    TEST_ASSERT_NULL(strstr(buf, "\"password\""));
    TEST_ASSERT_NULL(strstr(buf, "\"passwordHash\""));

    authProv.setForcedContext(true, AuthRole::ROLE_VIEWER);
    router.handleRequest(makeReq(HttpMethod::HTTP_M_GET, "/api/v1/config/backup"), resp);
    TEST_ASSERT_EQUAL_UINT16(403U, resp.httpStatus);

    // 6. Verify Phase 10 AuthorizationManager permission table entries for new routes
    const RoutePermissionEntry rBackup =
        AuthorizationManager::lookupRestEndpoint(HttpMethod::HTTP_M_GET, "/api/v1/config/backup");
    TEST_ASSERT_EQUAL(Permission::PERM_SECURITY_CONFIGURE, rBackup.requiredPermission);
    const RoutePermissionEntry rEnergy =
        AuthorizationManager::lookupRestEndpoint(HttpMethod::HTTP_M_PATCH, "/api/v1/energy/config");
    TEST_ASSERT_EQUAL(Permission::PERM_PUMP_CONFIGURE, rEnergy.requiredPermission);
    TEST_ASSERT_TRUE(rEnergy.requiresCsrf);
    const RoutePermissionEntry rExport =
        AuthorizationManager::lookupRestEndpoint(HttpMethod::HTTP_M_GET, "/api/v1/export/sessions");
    TEST_ASSERT_EQUAL(Permission::PERM_HISTORY_READ, rExport.requiredPermission);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_energy_estimator_kw_hp_ngn_and_validation);
    RUN_TEST(test_csv_formula_injection_sanitization);
    RUN_TEST(test_analytics_summary_energy_and_export_endpoints);
    RUN_TEST(test_calibration_stability_preview_cancel_and_config_backup_rbac);
    return UNITY_END();
}
