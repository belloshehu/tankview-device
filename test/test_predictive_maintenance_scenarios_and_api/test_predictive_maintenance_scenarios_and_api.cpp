#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include "ApiRouter.h"
#include "AuthenticationManager.h"
#include "BleManager.h"
#include "CommandGateway.h"
#include "DeviceIdentity.h"
#include "MenuManager.h"
#include "MockBoardHal.h"
#include "MockFileSystem.h"
#include "MockGraphicalDisplay.h"
#include "MockKeyValueStore.h"
#include "PredictiveMaintenanceEngine.h"
#include "PumpController.h"
#include "RateLimiter.h"
#include "ResourceManager.h"
#include "SafetyManager.h"
#include "SecurityMiddleware.h"
#include "SensorConfigurationService.h"
#include "SensorManager.h"
#include "StorageManager.h"
#include "TimeService.h"

using namespace tankview;
using namespace tankview::api;
using namespace tankview::auth;
using namespace tankview::ble;
using namespace tankview::commands;
using namespace tankview::hal;
using namespace tankview::maintenance;
using namespace tankview::ui;
using namespace tankview::display;
using namespace tankview::pump;
using namespace tankview::ratelimit;
using namespace tankview::resources;
using namespace tankview::safety;
using namespace tankview::security;
using namespace tankview::sensors;
using namespace tankview::storage;
using namespace tankview::tank;
using namespace tankview::timesvc;

void setUp(void) {}
void tearDown(void) {}

namespace {

PumpSessionFeatureInput makeSession(uint32_t uptimeSec, uint32_t durationSec,
                                    float startPct, float endPct, float volLiters,
                                    SensorType sensor = SensorType::PRESSURE_HX710,
                                    uint32_t cfgRev = 1UL, uint32_t calRev = 1UL) {
    PumpSessionFeatureInput in{};
    in.measurementValid      = true;
    in.calibrated            = true;
    in.sensorType            = sensor;
    in.floatMode             = FloatControlMode::CABLE_HYSTERESIS;
    in.tankGeometry          = TankGeometryType::VERTICAL_CYLINDER;
    in.operatingMode         = static_cast<uint8_t>(PumpMode::AUTOMATIC);
    in.configRevision        = cfgRev;
    in.calibrationRevision   = calRev;
    in.startThresholdPct     = 20.0f;
    in.stopThresholdPct      = 80.0f;
    in.hasLevels             = (sensor != SensorType::FLOAT_SWITCH);
    in.startLevelPct         = startPct;
    in.endLevelPct           = endPct;
    in.hasVolume             = (sensor != SensorType::FLOAT_SWITCH);
    in.volumeAddedLiters     = volLiters;
    in.durationSec           = durationSec;
    in.uncertaintyPct        = 1.5f;
    in.uptimeSec             = uptimeSec;
    return in;
}

void seedNominalPumpBaseline(PredictiveMaintenanceEngine& eng, MockClock& clk,
                             uint32_t count = 6UL, uint32_t durSec = 600UL,
                             float volLiters = 1200.0f,
                             SensorType sensor = SensorType::PRESSURE_HX710) {
    for (uint32_t i = 0; i < count; ++i) {
        clk.advanceMs(7200000UL);
        eng.onPumpSessionCompleted(makeSession(static_cast<uint32_t>(clk.millis() / 1000UL),
                                               durSec, 20.0f, 80.0f, volLiters, sensor));
    }
}

void seedNominalDepletionBaseline(PredictiveMaintenanceEngine& eng, MockClock& clk,
                                  uint32_t count = 6UL, float lph = 40.0f,
                                  bool synced = true, uint8_t hour = 10U) {
    for (uint32_t i = 0; i < count; ++i) {
        clk.advanceMs(3600000UL);
        DepletionFeatureInput d{};
        d.measurementValid  = true;
        d.calibrated        = true;
        d.pumpCommandedOn   = false;
        d.sensorType        = SensorType::PRESSURE_HX710;
        d.configRevision    = 1UL;
        d.calibrationRevision = 1UL;
        d.netDepletionLph   = lph;
        d.levelDropPctPerHr = 2.0f;
        d.observationSec    = 1800UL;
        d.wallClockSynced   = synced;
        d.hourOfDay         = hour;
        d.uptimeSec         = static_cast<uint32_t>(clk.millis() / 1000UL);
        eng.onDepletionObserved(d);
    }
}

bool hasActiveCode(const PredictiveMaintenanceEngine& eng, DiagnosticCode code) {
    for (size_t i = 0; i < eng.getFindingCount(); ++i) {
        const auto* f = eng.getFindingAt(i);
        if (f && f->code == code &&
            (f->status == FindingStatus::FSTAT_ACTIVE ||
             f->status == FindingStatus::FSTAT_ACKNOWLEDGED ||
             f->status == FindingStatus::FSTAT_INVESTIGATION_REQUIRED ||
             f->status == FindingStatus::FSTAT_RECURRED)) {
            return true;
        }
    }
    return false;
}

class MockHealthProv : public syshealth::ISystemHealthProvider {
public:
    uint32_t freeHeap = 140000UL;
    uint32_t maxBlock = 90000UL;
    uint32_t getFreeHeapBytes() const override { return freeHeap; }
    uint32_t getMinFreeHeapBytes() const override { return freeHeap; }
    uint32_t getLargestFreeBlockBytes() const override { return maxBlock; }
    uint32_t getTotalHeapBytes() const override { return 327680UL; }
    uint32_t getInternalFreeHeapBytes() const override { return freeHeap; }
    uint32_t getPsramSizeBytes() const override { return 0UL; }
    uint32_t getFreePsramBytes() const override { return 0UL; }
    uint32_t getFlashChipSizeBytes() const override { return 4194304UL; }
    uint32_t getSketchSizeBytes() const override { return 1580000UL; }
    uint32_t getFreeSketchSpaceBytes() const override { return 1703936UL; }
    uint32_t getCpuFreqMhz() const override { return 240UL; }
    uint8_t  getChipCores() const override { return 2U; }
    uint8_t  getChipRevision() const override { return 1U; }
    const char* getChipModel() const override { return "ESP32-SIM"; }
    syshealth::SystemResetReason getResetReason() const override {
        return syshealth::SystemResetReason::POWER_ON;
    }
    bool isTaskHealthOk() const override { return true; }
};

class MockBleTransport : public IBleTransport {
public:
    uint32_t                sentFrames  = 0UL;
    uint8_t                 lastFrame[256]{};
    size_t                  lastFrameLen = 0U;
    IBleTransportCallbacks* cb          = nullptr;

    bool init(const char*, const BleDeviceInfoPayload&, IBleTransportCallbacks* callbacks) override {
        cb = callbacks;
        return true;
    }
    void shutdown() override {}
    bool startAdvertising(const char*, uint16_t, uint16_t, uint32_t, bool) override { return true; }
    void stopAdvertising() override {}
    void disconnectClient(uint16_t) override {}
    bool sendFrame(uint16_t, BleChannel, bool, const uint8_t* data, size_t len) override {
        ++sentFrames;
        lastFrameLen = (len < sizeof(lastFrame)) ? len : sizeof(lastFrame);
        memcpy(lastFrame, data, lastFrameLen);
        return true;
    }
    bool removeBond(const uint8_t[6], uint8_t) override { return true; }
    void clearAllBonds() override {}
};

class MockConfigStorage : public storage::IConfigurationStorage {
public:
    storage::StorageStatus init() override { return storage::StorageStatus::OK; }
    bool isInitialized() const override { return true; }
    uint32_t getWriteCount() const override { return 0UL; }
    storage::StorageStatus load(storage::PersistedSystemConfig&) override {
        return storage::StorageStatus::NOT_FOUND;
    }
    storage::StorageStatus save(const storage::PersistedSystemConfig&) override {
        return storage::StorageStatus::OK;
    }
    storage::StorageStatus erase() override { return storage::StorageStatus::OK; }
};

}  // namespace

// ============================================================================
// SECTION 57 & 60: 19-SCENARIO SIMULATION SUITE + SYNTHETIC EVALUATION METRICS
// ============================================================================
void test_19_simulation_scenarios_and_synthetic_metrics() {
    uint32_t tp = 0UL;
    uint32_t fp = 0UL;
    uint32_t tn = 0UL;
    uint32_t fn = 0UL;
    uint32_t totalDelayObs = 0UL;
    uint32_t delaySamples  = 0UL;

    // S1: Normal stable operation (expected NEGATIVE -> TN)
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        seedNominalPumpBaseline(eng, clk, 12UL, 600UL, 1200.0f);
        if (eng.getStatusSnapshot().activeFindingCount == 0U &&
            eng.getStatusSnapshot().overallHealth == HealthIndicator::HIND_HEALTHY) {
            ++tn;
        } else {
            ++fp;
        }
        TEST_ASSERT_EQUAL_UINT8(0U, eng.getStatusSnapshot().activeFindingCount);
    }

    // S2: Gradual pump performance degradation (+45% fill time over 6 runs -> expected POSITIVE -> TP)
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        seedNominalPumpBaseline(eng, clk, 6UL, 600UL, 1200.0f);
        uint32_t delay = 0UL;
        for (uint32_t step = 1UL; step <= 6UL; ++step) {
            clk.advanceMs(7200000UL);
            const uint32_t dur = 600UL + step * 60UL;
            eng.onPumpSessionCompleted(makeSession(static_cast<uint32_t>(clk.millis() / 1000UL),
                                                   dur, 20.0f, 80.0f, 1200.0f));
            if (delay == 0UL && eng.getStatusSnapshot().activeFindingCount > 0U) {
                delay = step;
            }
        }
        const bool det = (eng.getStatusSnapshot().activeFindingCount > 0U);
        if (det) { ++tp; totalDelayObs += delay; ++delaySamples; } else { ++fn; }
        TEST_ASSERT_TRUE(det);
    }

    // S3: Rapid fill-time deterioration (+60% jump -> expected POSITIVE -> TP)
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        seedNominalPumpBaseline(eng, clk, 6UL, 600UL, 1200.0f);
        uint32_t delay = 0UL;
        for (uint32_t step = 1UL; step <= 3UL; ++step) {
            clk.advanceMs(7200000UL);
            eng.onPumpSessionCompleted(makeSession(static_cast<uint32_t>(clk.millis() / 1000UL),
                                                   960UL, 20.0f, 80.0f, 1200.0f));
            if (delay == 0UL && eng.getStatusSnapshot().activeFindingCount > 0U) {
                delay = step;
            }
        }
        const bool det = (eng.getStatusSnapshot().activeFindingCount > 0U);
        if (det) { ++tp; totalDelayObs += delay; ++delaySamples; } else { ++fn; }
        TEST_ASSERT_TRUE(det);
        TEST_ASSERT_EQUAL_UINT32(2UL, delay);  // Persistence=2 -> detected on 2nd session
    }

    // S4: Suspected airlock / hydraulic delivery loss (duration >= 90s, level delta < 2% -> TP)
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        seedNominalPumpBaseline(eng, clk, 6UL, 600UL, 1200.0f);
        uint32_t delay = 0UL;
        for (uint32_t step = 1UL; step <= 3UL; ++step) {
            clk.advanceMs(3600000UL);
            eng.onPumpSessionCompleted(makeSession(static_cast<uint32_t>(clk.millis() / 1000UL),
                                                   180UL, 25.0f, 25.5f, 5.0f));
            if (delay == 0UL && hasActiveCode(eng, DiagnosticCode::DCODE_PUMP_ABNORMAL_FILL_PROGRESS)) {
                delay = step;
            }
        }
        const bool det = hasActiveCode(eng, DiagnosticCode::DCODE_PUMP_ABNORMAL_FILL_PROGRESS);
        if (det) { ++tp; totalDelayObs += delay; ++delaySamples; } else { ++fn; }
        TEST_ASSERT_TRUE(det);
    }

    // S5: Float switch bounce degradation -> TP
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        uint32_t delay = 0UL;
        for (uint32_t step = 1UL; step <= 4UL; ++step) {
            clk.advanceMs(60000UL);
            SensorDiagnosticInput s{};
            s.primarySensor         = SensorType::FLOAT_SWITCH;
            s.primaryValid          = true;
            s.calibrated            = true;
            s.floatTransitionsDelta = 6UL;
            s.uptimeSec             = static_cast<uint32_t>(clk.millis() / 1000UL);
            eng.onSensorObservation(s);
            if (delay == 0UL && hasActiveCode(eng, DiagnosticCode::DCODE_SENSOR_FLOAT_INSTABILITY)) {
                delay = step;
            }
        }
        const bool det = hasActiveCode(eng, DiagnosticCode::DCODE_SENSOR_FLOAT_INSTABILITY);
        if (det) { ++tp; totalDelayObs += delay; ++delaySamples; } else { ++fn; }
        TEST_ASSERT_TRUE(det);
    }

    // S6: Stuck sensor during pumping (unchanged reading with pump ON >= 120s -> TP)
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        uint32_t delay = 0UL;
        for (uint32_t step = 1UL; step <= 4UL; ++step) {
            clk.advanceMs(60000UL);
            SensorDiagnosticInput s{};
            s.primarySensor                  = SensorType::FLOAT_SWITCH;
            s.primaryValid                   = true;
            s.calibrated                     = true;
            s.pumpCommandedOn                = true;
            s.pumpRunSec                     = 180UL;
            s.measurementUnchangedDuringFill = true;
            s.uptimeSec                      = static_cast<uint32_t>(clk.millis() / 1000UL);
            eng.onSensorObservation(s);
            if (delay == 0UL && hasActiveCode(eng, DiagnosticCode::DCODE_SENSOR_SUSPECTED_STUCK)) {
                delay = step;
            }
        }
        const bool det = hasActiveCode(eng, DiagnosticCode::DCODE_SENSOR_SUSPECTED_STUCK);
        if (det) { ++tp; totalDelayObs += delay; ++delaySamples; } else { ++fn; }
        TEST_ASSERT_TRUE(det);
    }

    // S7: Reed sensor noisy / erratic oscillations -> TP
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        uint32_t delay = 0UL;
        for (uint32_t step = 1UL; step <= 4UL; ++step) {
            clk.advanceMs(60000UL);
            SensorDiagnosticInput s{};
            s.primarySensor             = SensorType::RESISTIVE_REED;
            s.primaryValid              = true;
            s.calibrated                = true;
            s.reedStepOscillationsDelta = 7UL;
            s.noiseStdDev               = 9.5f;
            s.uptimeSec                 = static_cast<uint32_t>(clk.millis() / 1000UL);
            eng.onSensorObservation(s);
            if (delay == 0UL && hasActiveCode(eng, DiagnosticCode::DCODE_SENSOR_REED_NOISE_OR_OSCILL)) {
                delay = step;
            }
        }
        const bool det = hasActiveCode(eng, DiagnosticCode::DCODE_SENSOR_REED_NOISE_OR_OSCILL);
        if (det) { ++tp; totalDelayObs += delay; ++delaySamples; } else { ++fn; }
        TEST_ASSERT_TRUE(det);
    }

    // S8: HX710B pressure drift & timeouts -> TP
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        uint32_t delay = 0UL;
        for (uint32_t step = 1UL; step <= 4UL; ++step) {
            clk.advanceMs(60000UL);
            SensorDiagnosticInput s{};
            s.primarySensor      = SensorType::PRESSURE_HX710;
            s.primaryValid       = true;
            s.calibrated         = true;
            s.timeoutCountDelta  = 4UL;
            s.zeroOffsetDriftPct = 8.5f;
            s.noiseStdDev        = 6.0f;
            s.uptimeSec          = static_cast<uint32_t>(clk.millis() / 1000UL);
            eng.onSensorObservation(s);
            if (delay == 0UL && hasActiveCode(eng, DiagnosticCode::DCODE_SENSOR_PRESSURE_TIMEOUTS)) {
                delay = step;
            }
        }
        const bool det = hasActiveCode(eng, DiagnosticCode::DCODE_SENSOR_PRESSURE_TIMEOUTS) &&
                         hasActiveCode(eng, DiagnosticCode::DCODE_SENSOR_PRESSURE_DRIFT_OR_NOISE);
        if (det) { ++tp; totalDelayObs += delay; ++delaySamples; } else { ++fn; }
        TEST_ASSERT_TRUE(det);
    }

    // S9: Secondary sensor disagreement exceeding combined uncertainty -> TP
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        uint32_t delay = 0UL;
        for (uint32_t step = 1UL; step <= 4UL; ++step) {
            clk.advanceMs(60000UL);
            SensorDiagnosticInput s{};
            s.primarySensor           = SensorType::PRESSURE_HX710;
            s.secondarySensor         = SensorType::RESISTIVE_REED;
            s.primaryValid            = true;
            s.secondaryValid          = true;
            s.calibrated              = true;
            s.primaryLevelPct         = 82.0f;
            s.secondaryLevelPct       = 50.0f;  // 32% gap > (1.5 + 5 + 8 = 14.5%)
            s.primaryUncertaintyPct   = 1.5f;
            s.secondaryUncertaintyPct = 5.0f;
            s.uptimeSec               = static_cast<uint32_t>(clk.millis() / 1000UL);
            eng.onSensorObservation(s);
            if (delay == 0UL && hasActiveCode(eng, DiagnosticCode::DCODE_SENSOR_SECONDARY_DISAGREEMENT)) {
                delay = step;
            }
        }
        const bool det = hasActiveCode(eng, DiagnosticCode::DCODE_SENSOR_SECONDARY_DISAGREEMENT);
        if (det) { ++tp; totalDelayObs += delay; ++delaySamples; } else { ++fn; }
        TEST_ASSERT_TRUE(det);
    }

    // S10: Abnormal persistent pump-off depletion (3.0x baseline -> TP)
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        seedNominalDepletionBaseline(eng, clk, 6UL, 40.0f, true, 2U);
        uint32_t delay = 0UL;
        for (uint32_t step = 1UL; step <= 3UL; ++step) {
            clk.advanceMs(3600000UL);
            DepletionFeatureInput d{};
            d.measurementValid = true;
            d.calibrated       = true;
            d.sensorType       = SensorType::PRESSURE_HX710;
            d.netDepletionLph  = 120.0f;  // 3.0x quiet baseline
            d.observationSec   = 1800UL;
            d.wallClockSynced  = true;
            d.hourOfDay        = 2U;
            d.uptimeSec        = static_cast<uint32_t>(clk.millis() / 1000UL);
            eng.onDepletionObserved(d);
            if (delay == 0UL && hasActiveCode(eng, DiagnosticCode::DCODE_DEPLETION_ABNORMAL_PERSISTENT)) {
                delay = step;
            }
        }
        const bool det = hasActiveCode(eng, DiagnosticCode::DCODE_DEPLETION_ABNORMAL_PERSISTENT);
        if (det) { ++tp; totalDelayObs += delay; ++delaySamples; } else { ++fn; }
        TEST_ASSERT_TRUE(det);
    }

    // S11: Sudden high-depletion event (4.5x baseline -> WARNING severity -> TP)
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        seedNominalDepletionBaseline(eng, clk, 6UL, 40.0f, false, 0U);
        uint32_t delay = 0UL;
        for (uint32_t step = 1UL; step <= 3UL; ++step) {
            clk.advanceMs(1800000UL);
            DepletionFeatureInput d{};
            d.measurementValid = true;
            d.calibrated       = true;
            d.sensorType       = SensorType::PRESSURE_HX710;
            d.netDepletionLph  = 185.0f;
            d.observationSec   = 1200UL;
            d.wallClockSynced  = false;
            d.uptimeSec        = static_cast<uint32_t>(clk.millis() / 1000UL);
            eng.onDepletionObserved(d);
            if (delay == 0UL && hasActiveCode(eng, DiagnosticCode::DCODE_DEPLETION_ABNORMAL_PERSISTENT)) {
                delay = step;
            }
        }
        const bool det = hasActiveCode(eng, DiagnosticCode::DCODE_DEPLETION_ABNORMAL_PERSISTENT);
        if (det) { ++tp; totalDelayObs += delay; ++delaySamples; } else { ++fn; }
        TEST_ASSERT_TRUE(det);
    }

    // S12: Excessive pump cycling (7 starts inside 1 hour -> TP)
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        uint32_t delay = 0UL;
        for (uint32_t i = 1UL; i <= 8UL; ++i) {
            clk.advanceMs(300000UL);  // 5 min apart
            eng.onPumpSessionCompleted(makeSession(static_cast<uint32_t>(clk.millis() / 1000UL),
                                                   30UL, 75.0f, 80.0f, 100.0f));
            if (delay == 0UL && hasActiveCode(eng, DiagnosticCode::DCODE_CYCLING_EXCESSIVE_FREQUENCY)) {
                delay = i;
            }
        }
        const bool det = hasActiveCode(eng, DiagnosticCode::DCODE_CYCLING_EXCESSIVE_FREQUENCY);
        if (det) { ++tp; totalDelayObs += 2UL; ++delaySamples; } else { ++fn; }
        TEST_ASSERT_TRUE(det);
    }

    // S13: Increasing prediction residual / drift on direct ground truth -> TP
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        for (uint32_t i = 0; i < 6UL; ++i) {
            eng.onPredictionEvaluated(true, 615.0f, 600.0f, 1UL, (i + 1UL) * 3600UL);
        }
        uint32_t delay = 0UL;
        for (uint32_t step = 1UL; step <= 3UL; ++step) {
            eng.onPredictionEvaluated(true, 615.0f, 920.0f, 1UL, (7UL + step) * 3600UL);
            if (delay == 0UL && hasActiveCode(eng, DiagnosticCode::DCODE_PREDICTION_ERROR_INCREASING)) {
                delay = step;
            }
        }
        const bool det = hasActiveCode(eng, DiagnosticCode::DCODE_PREDICTION_ERROR_INCREASING);
        if (det) { ++tp; totalDelayObs += delay; ++delaySamples; } else { ++fn; }
        TEST_ASSERT_TRUE(det);
    }

    // S14: Repeated controller resets / watchdog instability -> TP
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        ControllerReliabilityInput c{};
        c.watchdogResetCount = 3UL;
        c.unexpectedResetCount = 2UL;
        c.uptimeSec = 3600UL;
        eng.onControllerHealthObserved(c);
        c.uptimeSec = 4200UL;
        eng.onControllerHealthObserved(c);
        const bool det = hasActiveCode(eng, DiagnosticCode::DCODE_CONTROLLER_INSTABILITY);
        if (det) { ++tp; totalDelayObs += 2UL; ++delaySamples; } else { ++fn; }
        TEST_ASSERT_TRUE(det);
    }

    // S15: Unsynchronized clock operation (pump/depletion work cleanly; time-of-day reports INSUFFICIENT_DATA -> TN)
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        seedNominalPumpBaseline(eng, clk, 6UL, 600UL, 1200.0f);
        eng.tick(10UL, 6UL, false, 0ULL);
        const bool clean = (eng.getCapabilities().timeOfDayPatternAnalysis ==
                            CapabilitySupportState::CAP_INSUFFICIENT_DATA) &&
                           (eng.getStatusSnapshot().activeFindingCount == 0U);
        if (clean) { ++tn; } else { ++fp; }
        TEST_ASSERT_TRUE(clean);
    }

    // S16: Tank/pump/sensor configuration change segments baseline without false alarm -> TN
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        seedNominalPumpBaseline(eng, clk, 6UL, 600UL, 1200.0f, SensorType::PRESSURE_HX710);
        // Change tank config revision (larger tank takes 1200 s normally)
        for (uint32_t i = 0; i < 6UL; ++i) {
            clk.advanceMs(7200000UL);
            eng.onPumpSessionCompleted(makeSession(static_cast<uint32_t>(clk.millis() / 1000UL),
                                                   1200UL, 20.0f, 80.0f, 2400.0f,
                                                   SensorType::PRESSURE_HX710, 2UL, 1UL));
        }
        const bool clean = (eng.getStatusSnapshot().activeFindingCount == 0U) &&
                           (eng.getBaselines().getSegmentCount() >= 2UL);
        if (clean) { ++tn; } else { ++fp; }
        TEST_ASSERT_TRUE(clean);
    }

    // S17: Gradual legitimate seasonal shift (slow +2% per session stays within adaptive bounds -> TN)
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        seedNominalPumpBaseline(eng, clk, 6UL, 600UL, 1200.0f);
        for (uint32_t i = 1UL; i <= 5UL; ++i) {
            clk.advanceMs(86400000UL);
            eng.onPumpSessionCompleted(makeSession(static_cast<uint32_t>(clk.millis() / 1000UL),
                                                   600UL + i * 12UL, 20.0f, 80.0f, 1200.0f));
        }
        const bool clean = (eng.getStatusSnapshot().activeFindingCount == 0U);
        if (clean) { ++tn; } else { ++fp; }
        TEST_ASSERT_TRUE(clean);
    }

    // S18: Post-maintenance improvement verification (3 clean cycles verify improvement -> TN/resolved)
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        seedNominalPumpBaseline(eng, clk, 6UL, 600UL, 1200.0f);
        for (uint32_t i = 0; i < 2UL; ++i) {
            clk.advanceMs(7200000UL);
            eng.onPumpSessionCompleted(makeSession(static_cast<uint32_t>(clk.millis() / 1000UL),
                                                   950UL, 20.0f, 80.0f, 1200.0f));
        }
        TEST_ASSERT_TRUE(eng.getStatusSnapshot().activeFindingCount >= 1U);
        const uint32_t fid = eng.getFindingAt(0)->findingId;
        uint32_t recId = 0UL;
        TEST_ASSERT_TRUE(eng.recordMaintenance(MaintenanceCategory::MAINT_PUMP_INSPECTION, 50UL,
                                               10UL, false, 0ULL, fid, 1UL, "tech", "Serviced", recId));
        TEST_ASSERT_TRUE(eng.getStatusSnapshot().postMaintenanceVerifying);
        for (uint32_t i = 0; i < 3UL; ++i) {
            clk.advanceMs(7200000UL);
            eng.onPumpSessionCompleted(makeSession(static_cast<uint32_t>(clk.millis() / 1000UL),
                                                   605UL, 20.0f, 80.0f, 1200.0f));
        }
        TEST_ASSERT_FALSE(eng.getStatusSnapshot().postMaintenanceVerifying);
        TEST_ASSERT_TRUE(eng.getScheduler().getRecordAt(0)->improvementVerified);
        ++tn;
    }

    // S19: Post-maintenance unresolved abnormality (degraded runs continue after service -> TP)
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        seedNominalPumpBaseline(eng, clk, 6UL, 600UL, 1200.0f);
        for (uint32_t i = 0; i < 2UL; ++i) {
            clk.advanceMs(7200000UL);
            eng.onPumpSessionCompleted(makeSession(static_cast<uint32_t>(clk.millis() / 1000UL),
                                                   950UL, 20.0f, 80.0f, 1200.0f));
        }
        const uint32_t fid = eng.getFindingAt(0)->findingId;
        uint32_t recId = 0UL;
        TEST_ASSERT_TRUE(eng.recordMaintenance(MaintenanceCategory::MAINT_PUMP_INSPECTION, 50UL,
                                               10UL, false, 0ULL, fid, 1UL, "tech", "Checked", recId));
        for (uint32_t i = 0; i < 3UL; ++i) {
            clk.advanceMs(7200000UL);
            eng.onPumpSessionCompleted(makeSession(static_cast<uint32_t>(clk.millis() / 1000UL),
                                                   960UL, 20.0f, 80.0f, 1200.0f));
        }
        const bool stillAlerted = (eng.getStatusSnapshot().activeFindingCount >= 1U) &&
                                  !eng.getScheduler().getRecordAt(0)->improvementVerified;
        if (stillAlerted) { ++tp; totalDelayObs += 2UL; ++delaySamples; } else { ++fn; }
        TEST_ASSERT_TRUE(stillAlerted);
    }

    const float precision = (tp + fp > 0UL) ? (static_cast<float>(tp) / static_cast<float>(tp + fp)) : 0.0f;
    const float recall    = (tp + fn > 0UL) ? (static_cast<float>(tp) / static_cast<float>(tp + fn)) : 0.0f;
    const float meanDelay = (delaySamples > 0UL)
                                ? (static_cast<float>(totalDelayObs) / static_cast<float>(delaySamples))
                                : 0.0f;
    printf("\n[SIMULATED - SYNTHETIC EVALUATION] TP=%lu FP=%lu TN=%lu FN=%lu | Precision=%.1f%% Recall=%.1f%% MeanDelay=%.2f obs\n",
           static_cast<unsigned long>(tp), static_cast<unsigned long>(fp),
           static_cast<unsigned long>(tn), static_cast<unsigned long>(fn),
           static_cast<double>(precision * 100.0f), static_cast<double>(recall * 100.0f),
           static_cast<double>(meanDelay));

    TEST_ASSERT_EQUAL_UINT32(14UL, tp);
    TEST_ASSERT_EQUAL_UINT32(0UL, fp);
    TEST_ASSERT_EQUAL_UINT32(5UL, tn);
    TEST_ASSERT_EQUAL_UINT32(0UL, fn);
}

// ============================================================================
// SECTION 59: 10 FALSE-POSITIVE PREVENTION SCENARIOS
// ============================================================================
void test_10_false_positive_prevention_scenarios() {
    // FP-1: Cold-start insufficient data (even large variance must not raise false alarms)
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        for (uint32_t i = 0; i < 3UL; ++i) {
            clk.advanceMs(3600000UL);
            eng.onPumpSessionCompleted(makeSession((i + 1UL) * 3600UL, 500UL + i * 250UL, 20.0f, 80.0f, 1200.0f));
        }
        TEST_ASSERT_EQUAL_UINT8(0U, eng.getStatusSnapshot().activeFindingCount);
    }

    // FP-2: Single transient outlier followed by normal recovery -> persistence prevents alert!
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        seedNominalPumpBaseline(eng, clk, 6UL, 600UL, 1200.0f);
        clk.advanceMs(7200000UL);
        eng.onPumpSessionCompleted(makeSession(static_cast<uint32_t>(clk.millis() / 1000UL),
                                               1050UL, 20.0f, 80.0f, 1200.0f));
        TEST_ASSERT_EQUAL_UINT8(0U, eng.getStatusSnapshot().activeFindingCount);
        clk.advanceMs(7200000UL);
        eng.onPumpSessionCompleted(makeSession(static_cast<uint32_t>(clk.millis() / 1000UL),
                                               605UL, 20.0f, 80.0f, 1200.0f));
        TEST_ASSERT_EQUAL_UINT8(0U, eng.getStatusSnapshot().activeFindingCount);
    }

    // FP-3: Legitimate temporary high morning water demand matching learned morning ToD bucket
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        // Learn quiet 2 AM (40 L/h) and busy 7 AM (110 L/h) patterns together during baseline formation
        for (uint32_t d = 0; d < 3UL; ++d) {
            clk.advanceMs(36000000UL);
            DepletionFeatureInput night{};
            night.measurementValid = true;
            night.calibrated       = true;
            night.sensorType       = SensorType::PRESSURE_HX710;
            night.netDepletionLph  = 40.0f;
            night.observationSec   = 1800UL;
            night.wallClockSynced  = true;
            night.hourOfDay        = 2U;
            night.uptimeSec        = static_cast<uint32_t>(clk.millis() / 1000UL);
            eng.onDepletionObserved(night);

            clk.advanceMs(18000000UL);
            DepletionFeatureInput dep{};
            dep.measurementValid = true;
            dep.calibrated       = true;
            dep.sensorType       = SensorType::PRESSURE_HX710;
            dep.netDepletionLph  = 110.0f;
            dep.observationSec   = 1800UL;
            dep.wallClockSynced  = true;
            dep.hourOfDay        = 7U;
            dep.uptimeSec        = static_cast<uint32_t>(clk.millis() / 1000UL);
            eng.onDepletionObserved(dep);
        }
        // Normal morning 115 L/h should NOT trigger abnormal depletion against learned 7 AM bucket
        clk.advanceMs(86400000UL);
        DepletionFeatureInput morning{};
        morning.measurementValid = true;
        morning.calibrated       = true;
        morning.sensorType       = SensorType::PRESSURE_HX710;
        morning.netDepletionLph  = 115.0f;
        morning.observationSec   = 1800UL;
        morning.wallClockSynced  = true;
        morning.hourOfDay        = 7U;
        morning.uptimeSec        = static_cast<uint32_t>(clk.millis() / 1000UL);
        eng.onDepletionObserved(morning);
        TEST_ASSERT_FALSE(hasActiveCode(eng, DiagnosticCode::DCODE_DEPLETION_ABNORMAL_PERSISTENT));
    }

    // FP-4: Intentional short manual pump run (manualAbnormal=true excluded)
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        seedNominalPumpBaseline(eng, clk, 6UL, 600UL, 1200.0f);
        auto m = makeSession(static_cast<uint32_t>(clk.millis() / 1000UL) + 3600UL, 25UL, 60.0f, 65.0f, 100.0f);
        m.manualAbnormal = true;
        eng.onPumpSessionCompleted(m);
        TEST_ASSERT_EQUAL_UINT8(0U, eng.getStatusSnapshot().activeFindingCount);
    }

    // FP-5: Partial fill interrupted by operator stop -> excluded, no false alarm
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        seedNominalPumpBaseline(eng, clk, 6UL, 600UL, 1200.0f);
        auto p = makeSession(static_cast<uint32_t>(clk.millis() / 1000UL) + 3600UL, 150UL, 20.0f, 35.0f, 300.0f);
        p.interrupted = true;
        eng.onPumpSessionCompleted(p);
        TEST_ASSERT_EQUAL_UINT8(0U, eng.getStatusSnapshot().activeFindingCount);
    }

    // FP-6: Power outage during filling (incomplete=true) -> excluded, no false alarm
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        seedNominalPumpBaseline(eng, clk, 6UL, 600UL, 1200.0f);
        auto po = makeSession(static_cast<uint32_t>(clk.millis() / 1000UL) + 3600UL, 90UL, 20.0f, 29.0f, 180.0f);
        po.incomplete = true;
        eng.onPumpSessionCompleted(po);
        TEST_ASSERT_EQUAL_UINT8(0U, eng.getStatusSnapshot().activeFindingCount);
    }

    // FP-7: Planned sensor/tank reconfiguration -> segments baseline cleanly
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        seedNominalPumpBaseline(eng, clk, 6UL, 600UL, 1200.0f);
        eng.onConfigurationChanged(SensorType::RESISTIVE_REED, SensorType::NONE, true, 3UL, 2UL);
        TEST_ASSERT_EQUAL_UINT8(0U, eng.getStatusSnapshot().activeFindingCount);
        TEST_ASSERT_EQUAL(BaselineReadinessState::BSTATE_UNTRAINED,
                          eng.getStatusSnapshot().pumpBaselineReadiness);
    }

    // FP-8: Sensor calibration update invalidates sensor baseline only (no false drift alert)
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        seedNominalPumpBaseline(eng, clk, 6UL, 600UL, 1200.0f);
        eng.onConfigurationChanged(SensorType::PRESSURE_HX710, SensorType::NONE, true, 1UL, 2UL);
        TEST_ASSERT_EQUAL_UINT8(0U, eng.getStatusSnapshot().activeFindingCount);
    }

    // FP-9: Unchanged water level while pump is OFF -> MUST NOT trigger stuck sensor!
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        for (uint32_t i = 0; i < 6UL; ++i) {
            clk.advanceMs(600000UL);
            SensorDiagnosticInput s{};
            s.primarySensor                  = SensorType::PRESSURE_HX710;
            s.primaryValid                   = true;
            s.calibrated                     = true;
            s.pumpCommandedOn                = false;
            s.measurementUnchangedDuringFill = true;
            s.uptimeSec                      = static_cast<uint32_t>(clk.millis() / 1000UL);
            eng.onSensorObservation(s);
        }
        TEST_ASSERT_FALSE(hasActiveCode(eng, DiagnosticCode::DCODE_SENSOR_SUSPECTED_STUCK));
    }

    // FP-10: Different starting level (e.g. 50% -> 80% in 300s) normalized to full span -> zero false alarm!
    {
        MockClock clk;
        PredictiveMaintenanceEngine eng(clk);
        eng.init();
        seedNominalPumpBaseline(eng, clk, 6UL, 600UL, 1200.0f);
        for (uint32_t i = 0; i < 3UL; ++i) {
            clk.advanceMs(7200000UL);
            eng.onPumpSessionCompleted(makeSession(static_cast<uint32_t>(clk.millis() / 1000UL),
                                                   300UL, 50.0f, 80.0f, 600.0f));
        }
        TEST_ASSERT_EQUAL_UINT8(0U, eng.getStatusSnapshot().activeFindingCount);
    }
}

// ============================================================================
// INTEGRATION: REST API, BLE 0x70..0x75, GLCD OVERRIDE, RESOURCE DEFERRAL & SAFETY
// ============================================================================
void test_rest_api_ble_glcd_resource_deferral_and_safety_non_bypass() {
    MockClock clk;
    MockKeyValueStore kv;
    kv.init();
    TimeService ts(clk, &kv);
    ts.init();
    MockHealthProv healthProv;
    ResourceManager resMgr(healthProv, clk);
    resMgr.init();

    SensorManager sm(clk);
    sm.init();
    SafetyManager safety(clk, sm);
    safety.init();
    PredictiveMaintenanceEngine eng(clk, &kv, &resMgr);
    eng.init();

    // Seed baseline + 2 slow sessions to create an active finding
    seedNominalPumpBaseline(eng, clk, 6UL, 600UL, 1200.0f);
    for (uint32_t i = 0; i < 2UL; ++i) {
        clk.advanceMs(7200000UL);
        eng.onPumpSessionCompleted(makeSession(static_cast<uint32_t>(clk.millis() / 1000UL),
                                               950UL, 20.0f, 80.0f, 1200.0f));
    }
    TEST_ASSERT_TRUE(eng.getStatusSnapshot().activeFindingCount >= 1U);
    const uint32_t fid = eng.getFindingAt(0)->findingId;

    // 1. REST API checks (status, capabilities, findings, sabidude-summary, acknowledge, record)
    MockTestAuthProvider authProv;
    authProv.setForcedContext(true, AuthRole::ROLE_OPERATOR);
    SecurityMiddleware sec(authProv, clk);
    RateLimiter rl(clk);

    ApiServiceDeps deps{};
    deps.clock             = &clk;
    deps.security          = &sec;
    deps.rateLimiter       = &rl;
    deps.timeService       = &ts;
    deps.safetyManager     = &safety;
    deps.maintenanceEngine = &eng;
    ApiRouter router(deps);

    char buf[4096];
    ApiResponse resp{};
    resp.bodyBuf = buf;
    resp.bodyCap = sizeof(buf);

    ApiRequest getReq{};
    getReq.method = HttpMethod::HTTP_M_GET;
    strncpy(getReq.identity.clientIp, "192.168.4.2", sizeof(getReq.identity.clientIp) - 1U);
    strncpy(getReq.identity.requestId, "req-p16", sizeof(getReq.identity.requestId) - 1U);

    strncpy(getReq.path, "/api/v1/diagnostics/status", sizeof(getReq.path) - 1U);
    router.handleRequest(getReq, resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(resp.bodyBuf, "\"remainingUsefulLifeSupported\":false"));

    strncpy(getReq.path, "/api/v1/diagnostics/capabilities", sizeof(getReq.path) - 1U);
    router.handleRequest(getReq, resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(resp.bodyBuf, "\"motorCurrentMonitoring\":\"NOT_SUPPORTED\""));
    TEST_ASSERT_NOT_NULL(strstr(resp.bodyBuf, "\"flowMeterVerification\":\"NOT_SUPPORTED\""));

    strncpy(getReq.path, "/api/v1/diagnostics/sabidude-summary", sizeof(getReq.path) - 1U);
    router.handleRequest(getReq, resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(resp.bodyBuf, "\"schemaVersion\":\"sabidude-diag-v1\""));
    TEST_ASSERT_NOT_NULL(strstr(resp.bodyBuf, "\"onDeviceLlm\":false"));

    // Acknowledge finding via REST POST
    ApiRequest postReq = getReq;
    postReq.method     = HttpMethod::HTTP_M_POST;
    strncpy(postReq.contentType, "application/json", sizeof(postReq.contentType) - 1U);
    snprintf(postReq.path, sizeof(postReq.path), "/api/v1/diagnostics/findings/%lu/acknowledge",
             static_cast<unsigned long>(fid));
    postReq.body    = "{}";
    postReq.bodyLen = 2U;
    router.handleRequest(postReq, resp);
    TEST_ASSERT_EQUAL_UINT16(200U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(resp.bodyBuf, "\"clearsUnderlyingCondition\":false"));

    // Log maintenance record via REST POST (must NOT clear an active SafetyManager lockout!)
    safety.triggerEmergencyStop(clk.millis());
    TEST_ASSERT_TRUE(safety.isLockoutActive());
    strncpy(postReq.path, "/api/v1/maintenance/records", sizeof(postReq.path) - 1U);
    postReq.body    = "{\"category\":\"PUMP_INSPECTION\",\"notes\":\"Inspected strainer\"}";
    postReq.bodyLen = strlen(postReq.body);
    router.handleRequest(postReq, resp);
    TEST_ASSERT_EQUAL_UINT16(201U, resp.httpStatus);
    TEST_ASSERT_NOT_NULL(strstr(resp.bodyBuf, "\"clearsSafetyLockout\":false"));
    TEST_ASSERT_TRUE(safety.isLockoutActive());  // SafetyManager non-bypass invariant!

    // 2. BLE compact binary adapter verification (MSG_DIAG_SUMMARY_RSP over existing service)
    BleServiceDependencies bleDeps{};
    bleDeps.clock             = &clk;
    bleDeps.maintenanceEngine = &eng;
    BleTelemetryAdapter teleAdapter(bleDeps);
    BleLogicalMessage bleMsg{};
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_OK, teleAdapter.encodeMaintenanceSummary(7U, 1U, bleMsg));
    TEST_ASSERT_EQUAL(BleMsgType::MSG_DIAG_SUMMARY_RSP, bleMsg.msgType);
    TEST_ASSERT_TRUE(bleMsg.bodyLen >= 16U);

    // 3. GLCD menu verification: MAINTENANCE_STATUS present, CRITICAL_FAULT_ALERT still overrides!
    MockGraphicalDisplay disp;
    disp.init();
    MockRelay relay;
    PumpController pc(relay, clk, sm, safety, false);
    pc.init(PumpConfiguration::createSafeDefault());
    MockConfigStorage cfgStore;
    config::SensorConfigurationService cfgSvc(sm, pc, cfgStore);
    MenuManager menuMgr(sm, pc, cfgSvc, clk);
    menuMgr.attachSafetyServices(&safety);
    menuMgr.attachMaintenanceEngine(&eng);
    // Active safety lockout -> CRITICAL_FAULT_ALERT must take priority over maintenance display
    TEST_ASSERT_TRUE(menuMgr.isCriticalAlertTakingPriority());
    menuMgr.render(disp, clk.millis());

    // 4. ResourceManager HIGH/CRITICAL pressure defers diagnostic tick cleanly
    healthProv.freeHeap = 18000UL;
    healthProv.maxBlock = 10000UL;
    resMgr.tick(2048UL, 0UL, true);
    TEST_ASSERT_EQUAL(ResourcePressureState::PRESSURE_CRITICAL, resMgr.getPressureState());
    eng.tick(120UL, 300UL, false, 0ULL);
    TEST_ASSERT_TRUE(eng.getStatusSnapshot().resourceDeferred);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_19_simulation_scenarios_and_synthetic_metrics);
    RUN_TEST(test_10_false_positive_prevention_scenarios);
    RUN_TEST(test_rest_api_ble_glcd_resource_deferral_and_safety_non_bypass);
    return UNITY_END();
}
