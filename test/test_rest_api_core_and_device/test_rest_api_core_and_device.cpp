#include <string.h>
#include <unity.h>

#include "ApiRouter.h"
#include "CommandGateway.h"
#include "DeviceIdentity.h"
#include "FloatSwitch/FloatSwitchSensor.h"
#include "MockBoardHal.h"
#include "MockConfigurationStorage.h"
#include "MockFileSystem.h"
#include "MockKeyValueStore.h"
#include "PressureHX710/PressureHx710Sensor.h"
#include "PumpController.h"
#include "RateLimiter.h"
#include "ResistiveReed/ResistiveReedSensor.h"
#include "SafetyManager.h"
#include "SecurityMiddleware.h"
#include "SensorConfigurationService.h"
#include "SensorManager.h"
#include "StorageManager.h"
#include "TimeService.h"

using namespace tankview::api;
using namespace tankview::security;
using namespace tankview::ratelimit;
using namespace tankview::commands;
using namespace tankview::identity;
using namespace tankview::sensors;
using namespace tankview::pump;
using namespace tankview::safety;
using namespace tankview::config;
using namespace tankview::storage;
using namespace tankview::timesvc;
using namespace tankview::hal;

void setUp() {}
void tearDown() {}

namespace {
ApiRequest makeReq(HttpMethod m, const char* path, const char* body = nullptr,
                   const char* roleHeader = nullptr) {
    ApiRequest r{};
    r.method = m;
    strncpy(r.uri, path, sizeof(r.uri) - 1U);
    strncpy(r.path, path, sizeof(r.path) - 1U);
    strncpy(r.identity.clientIp, "192.168.1.50", sizeof(r.identity.clientIp) - 1U);
    strncpy(r.identity.requestId, "req-test", sizeof(r.identity.requestId) - 1U);
    if (body != nullptr) {
        strncpy(r.contentType, "application/json", sizeof(r.contentType) - 1U);
        r.body    = body;
        r.bodyLen = strlen(body);
    }
    if (roleHeader != nullptr) {
        strncpy(r.identity.authHeader, roleHeader, sizeof(r.identity.authHeader) - 1U);
    }
    return r;
}
}  // namespace

void test_device_public_endpoints_versioning_and_method_errors() {
    MockClock clk;
    DeviceIdentityService id;
    id.init();
    DefaultDenyAuthProvider authProv;
    SecurityMiddleware sec(authProv, clk);
    RateLimiter rl(clk);
    TimeService ts(clk, nullptr);
    ts.init();

    ApiServiceDeps deps{};
    deps.clock       = &clk;
    deps.identity    = &id;
    deps.security    = &sec;
    deps.rateLimiter = &rl;
    deps.timeService = &ts;
    ApiRouter router(deps);

    char buf[2048];
    ApiResponse resp{};
    resp.bodyBuf = buf;
    resp.bodyCap = sizeof(buf);

    router.handleRequest(makeReq(HttpMethod::HTTP_M_GET, "/api/v1/device"), resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"success\":true"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"apiVersion\":\"1\""));
    TEST_ASSERT_NOT_NULL(strstr(buf, id.getDeviceId()));

    router.handleRequest(makeReq(HttpMethod::HTTP_M_GET, "/api/v1/capabilities"), resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"factoryDefaultSensor\":\"FLOAT_SWITCH\""));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"physicalPumpActivationPermitted\":false"));

    router.handleRequest(makeReq(HttpMethod::HTTP_M_POST, "/api/v1/device"), resp);
    TEST_ASSERT_EQUAL_UINT16(405U, resp.httpStatus);

    router.handleRequest(makeReq(HttpMethod::HTTP_M_GET, "/api/v1/does-not-exist"), resp);
    TEST_ASSERT_EQUAL_UINT16(404U, resp.httpStatus);
}

void test_request_validation_malformed_json_non_finite_and_oversized() {
    MockClock clk;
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
    ApiRouter router(deps);

    char buf[2048];
    ApiResponse resp{};
    resp.bodyBuf = buf;
    resp.bodyCap = sizeof(buf);

    // Malformed JSON -> 400
    router.handleRequest(makeReq(HttpMethod::HTTP_M_POST, "/api/v1/pump/start", "{bad json"), resp);
    TEST_ASSERT_EQUAL_UINT16(400U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"MALFORMED_JSON\""));

    // Non-finite number -> 400
    router.handleRequest(
        makeReq(HttpMethod::HTTP_M_PATCH, "/api/v1/config", "{\"autoStartThresholdPct\":NaN}"),
        resp);
    TEST_ASSERT_EQUAL_UINT16(400U, resp.httpStatus);

    // Oversized payload -> 413
    ApiRequest bigReq     = makeReq(HttpMethod::HTTP_M_POST, "/api/v1/pump/start", "{}");
    bigReq.payloadTooLarge = true;
    router.handleRequest(bigReq, resp);
    TEST_ASSERT_EQUAL_UINT16(413U, resp.httpStatus);

    // Wrong Content-Type -> 400
    ApiRequest badCt = makeReq(HttpMethod::HTTP_M_POST, "/api/v1/pump/start", "{\"durationSec\":60}");
    strncpy(badCt.contentType, "text/plain", sizeof(badCt.contentType) - 1U);
    router.handleRequest(badCt, resp);
    TEST_ASSERT_EQUAL_UINT16(400U, resp.httpStatus);
}

void test_sensor_endpoints_float_default_no_fabricated_pct_and_revision_conflict() {
    MockClock clk;
    MockGpio gpio;
    MockAdc adc;
    MockHx710Bus hx710;
    MockRelay relay(true, true);
    relay.initSafeOff();

    PressureHx710Sensor pDrv(1U, hx710, clk);
    ResistiveReedSensor rDrv(2U, adc, clk);
    FloatSwitchSensor fDrv(3U, gpio, clk);
    SensorManager sm(clk);
    sm.attachSensors(&pDrv, &rDrv, &fDrv);

    MockConfigurationStorage cfgStore;
    SafetyManager safety(clk, sm, nullptr, nullptr, nullptr, nullptr, false);
    safety.init();
    PumpController pump(relay, clk, sm, safety, true);
    SensorConfigurationService cfgSvc(sm, pump, cfgStore);
    cfgSvc.loadOrApplyFactoryDefaults();
    sm.poll();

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
    deps.sensorManager  = &sm;
    deps.configService  = &cfgSvc;
    ApiRouter router(deps);

    char buf[2048];
    ApiResponse resp{};
    resp.bodyBuf = buf;
    resp.bodyCap = sizeof(buf);

    // Float default never fabricates continuous waterLevelPct!
    router.handleRequest(makeReq(HttpMethod::HTTP_M_GET, "/api/v1/sensors/status"), resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"primarySensor\":\"FLOAT_SWITCH\""));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"waterLevelPct\":null"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"waterDepthPct\":null"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"waterVolumePct\":null"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"floatControlMode\":\"CABLE_HYSTERESIS\""));

    // Config exposes authoritative tank geometry metadata
    router.handleRequest(makeReq(HttpMethod::HTTP_M_GET, "/api/v1/config"), resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"geometry\":\""));

    // Unsupported sensor rejected -> 422
    router.handleRequest(
        makeReq(HttpMethod::HTTP_M_PUT, "/api/v1/sensors/selection",
                "{\"primarySensor\":\"ULTRASONIC\"}"),
        resp);
    TEST_ASSERT_EQUAL_UINT16(422U, resp.httpStatus);

    // Stale configurationRevision -> 409 Conflict
    router.handleRequest(
        makeReq(HttpMethod::HTTP_M_PUT, "/api/v1/sensors/selection",
                "{\"primarySensor\":\"PRESSURE_HX710\",\"configurationRevision\":999}"),
        resp);
    TEST_ASSERT_EQUAL_UINT16(409U, resp.httpStatus);

    // Valid selection -> 202 Accepted via CommandGateway
    router.handleRequest(
        makeReq(HttpMethod::HTTP_M_PUT, "/api/v1/sensors/selection",
                "{\"primarySensor\":\"PRESSURE_HX710\",\"secondarySensor\":\"FLOAT_SWITCH\"}"),
        resp);
    TEST_ASSERT_EQUAL_UINT16(202U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"commandId\":\"cmd-"));
}

void test_calibration_session_bounds_invalid_commit_preserves_previous() {
    MockClock clk;
    MockKeyValueStore kv;
    kv.init();
    MockFileSystem fs;
    fs.mount();
    TimeService ts(clk, &kv);
    ts.init();
    StorageManager stor(kv, fs, clk, ts);
    stor.init();

    // Seed existing valid pressure calibration
    tankview::calibration::PressureCalibrationRecord orig =
        tankview::calibration::PressureCalibrationRecord::createDefault();
    orig.data = tankview::calibration::PressureCalibrationData::createTwoPoint(
        1000, 9000, 19620.0f, 1000UL);
    orig.calibrationRevision = 3U;
    stor.getCalibrationStore().savePressure(orig);

    MockTestAuthProvider authProv;
    authProv.setForcedContext(true, AuthRole::ROLE_ADMINISTRATOR);
    SecurityMiddleware sec(authProv, clk);
    RateLimiter rl(clk);

    ApiServiceDeps deps{};
    deps.clock          = &clk;
    deps.security       = &sec;
    deps.rateLimiter    = &rl;
    deps.storageManager = &stor;
    ApiRouter router(deps);

    char buf[2048];
    ApiResponse resp{};
    resp.bodyBuf = buf;
    resp.bodyCap = sizeof(buf);

    // Start calibration session
    router.handleRequest(makeReq(HttpMethod::HTTP_M_POST, "/api/v1/calibration/start",
                                 "{\"sensorType\":\"PRESSURE_HX710\"}"),
                         resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_TRUE(router.isCalibrationSessionActive());

    // Attempting commit with only 1 sample -> 422, previous valid calibration preserved!
    router.handleRequest(makeReq(HttpMethod::HTTP_M_POST, "/api/v1/calibration/sample",
                                 "{\"rawValue\":1200,\"referenceValue\":0}"),
                         resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);

    router.handleRequest(makeReq(HttpMethod::HTTP_M_POST, "/api/v1/calibration/commit", "{}"), resp);
    TEST_ASSERT_EQUAL_UINT16(422U, resp.httpStatus);

    tankview::calibration::PressureCalibrationRecord check{};
    stor.getCalibrationStore().loadPressure(check);
    TEST_ASSERT_EQUAL_UINT32(3U, check.calibrationRevision);
    TEST_ASSERT_EQUAL_INT32(9000, check.data.referencePressureRaw);

    // Cancel cleanly preserves original
    router.handleRequest(makeReq(HttpMethod::HTTP_M_POST, "/api/v1/calibration/cancel", "{}"), resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_FALSE(router.isCalibrationSessionActive());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_device_public_endpoints_versioning_and_method_errors);
    RUN_TEST(test_request_validation_malformed_json_non_finite_and_oversized);
    RUN_TEST(test_sensor_endpoints_float_default_no_fabricated_pct_and_revision_conflict);
    RUN_TEST(test_calibration_session_bounds_invalid_commit_preserves_previous);
    return UNITY_END();
}
