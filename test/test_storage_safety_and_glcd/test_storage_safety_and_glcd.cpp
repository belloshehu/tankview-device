#include <unity.h>

#include "FloatSwitch/FloatSwitchSensor.h"
#include "MenuManager.h"
#include "MockBoardHal.h"
#include "MockConfigurationStorage.h"
#include "MockFileSystem.h"
#include "MockGraphicalDisplay.h"
#include "MockKeyValueStore.h"
#include "MockSystemHealthProvider.h"
#include "PumpController.h"
#include "SafetyManager.h"
#include "SensorConfigurationService.h"
#include "SensorManager.h"
#include "StorageManager.h"
#include "SystemHealthMonitor.h"
#include "TimeService.h"

using namespace tankview;
using namespace tankview::hal;
using namespace tankview::display;
using namespace tankview::sensors;
using namespace tankview::pump;
using namespace tankview::safety;
using namespace tankview::fault;
using namespace tankview::storage;
using namespace tankview::config;
using namespace tankview::syshealth;
using namespace tankview::timesvc;
using namespace tankview::ui;

void setUp() {}
void tearDown() {}

void test_queue_exhaustion_preserves_critical_faults_and_storage_never_blocks_estop() {
    MockClock         clock;
    MockKeyValueStore kv;
    MockFileSystem    fs;
    TimeService       timeSvc(clock, &kv);
    StorageManager    mgr(kv, fs, clock, timeSvc);
    kv.init();
    timeSvc.init();
    mgr.init();

    // Fill write queue completely with noncritical water-level records
    for (size_t i = 0U; i < app_config::STORAGE_WRITE_QUEUE_CAPACITY; ++i) {
        PersistedWaterLevelRecord wr{};
        wr.sensorType       = SensorType::PRESSURE_HX710;
        wr.waterLevelPct    = OptionalFloat::some(40.0f);
        wr.measurementValid = true;
        TEST_ASSERT_EQUAL(StorageResult::SUCCESS, mgr.enqueueWaterLevel(wr, 1U, false));
    }
    TEST_ASSERT_EQUAL_UINT32(app_config::STORAGE_WRITE_QUEUE_CAPACITY,
                             mgr.getTelemetrySnapshot().pendingWriteCount);

    // Extra noncritical record is dropped explicitly; critical fault EVICTS a noncritical item!
    PersistedWaterLevelRecord extra{};
    TEST_ASSERT_EQUAL(StorageResult::BUSY, mgr.enqueueWaterLevel(extra, 1U, false));
    TEST_ASSERT_EQUAL_UINT32(1U, mgr.getTelemetrySnapshot().droppedNonCriticalCount);

    PersistedFaultRecord crit{};
    crit.faultId  = 99U;
    crit.code     = FaultCode::EMERGENCY_STOP_ACTIVE;
    crit.severity = FaultSeverity::CRITICAL;
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, mgr.enqueueFaultRecord(crit, 1U, false));
    TEST_ASSERT_EQUAL_UINT32(2U, mgr.getTelemetrySnapshot().droppedNonCriticalCount);

    // Verify emergency shutdown executes immediately WITHOUT touching filesystem writes!
    const uint32_t fsWritesBefore = fs.getWriteCount();
    MockGpio                 gpio;
    MockRelay                relay(true, false);
    MockSystemHealthProvider prov;
    SystemHealthMonitor      sysH(prov, clock, nullptr);
    FloatSwitchSensor        flt(3U, gpio, clock, MeasurementSource::SIMULATED);
    SensorManager            sm(clock);
    SafetyManager            safe(clock, sm, &sysH, nullptr, nullptr, nullptr, true);
    PumpController           pc(relay, clock, sm, safe, false);

    sysH.init();
    sm.attachSensors(nullptr, nullptr, &flt);
    safe.init(SafetyPolicyConfig::createSimulationDefault());
    safe.setImmediateShutdownHandler(
        [](void* ctx, const char* reason) {
            static_cast<PumpController*>(ctx)->emergencyStop(PumpCommandSource::SAFETY_MANAGER,
                                                             reason);
        },
        &pc);
    safe.triggerEmergencyStop(clock.millis());

    TEST_ASSERT_EQUAL(SafetyState::LOCKOUT, safe.getSafetyState());
    TEST_ASSERT_FALSE(relay.isEnergized());
    TEST_ASSERT_EQUAL_UINT32(fsWritesBefore, fs.getWriteCount());  // Zero FS writes during E-stop!
}

void test_glcd_statistics_and_storage_diagnostics_views() {
    MockClock                clock;
    MockGpio                 gpio;
    MockRelay                relay(true, false);
    MockSystemHealthProvider prov;
    SystemHealthMonitor      sysH(prov, clock, nullptr);
    MockKeyValueStore        kv;
    MockFileSystem           fs;
    TimeService              timeSvc(clock, &kv);
    StorageManager           storMgr(kv, fs, clock, timeSvc);
    MockConfigurationStorage cfgStorage;
    MockGraphicalDisplay     lcd;

    FloatSwitchSensor          flt(3U, gpio, clock, MeasurementSource::SIMULATED);
    SensorManager              sm(clock);
    SafetyManager              safe(clock, sm, &sysH, nullptr, nullptr, nullptr, true);
    PumpController             pc(relay, clock, sm, safe, false);
    SensorConfigurationService cfgSvc(sm, pc, cfgStorage, nullptr);
    MenuManager                menu(sm, pc, cfgSvc, clock);

    kv.init();
    timeSvc.init();
    storMgr.init();
    sysH.init();
    lcd.init();
    sm.attachSensors(nullptr, nullptr, &flt);
    safe.init(SafetyPolicyConfig::createSimulationDefault());
    cfgSvc.loadOrApplyFactoryDefaults();
    menu.attachSafetyServices(&safe, nullptr);
    menu.attachStorageManager(&storMgr);

    // Record a session so Statistics shows real values
    PersistedPumpSession s{};
    s.sessionId            = 1U;
    s.monotonicDurationSec = 150UL;
    s.durationKnown        = true;
    s.normalCompletion     = true;
    s.dataQuality          = DataQuality::VALID;
    storMgr.finalizeDurablePumpSession(s);

    // Navigate via SW1 short clicks from HOME -> PUMP_STATUS -> DIAGNOSTICS -> PUMP_SAFETY
    // -> SYSTEM_HEALTH -> STATISTICS -> STORAGE_DIAGNOSTICS
    for (int i = 0; i < 5; ++i) {
        menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, clock.millis(), 50U});
    }
    TEST_ASSERT_EQUAL(MenuView::STATISTICS, menu.getCurrentView());
    menu.render(lcd, clock.millis());
    TEST_ASSERT_TRUE(lcd.hasRenderedTextContaining("Statistics"));
    TEST_ASSERT_TRUE(lcd.hasRenderedTextContaining("Sess:1"));

    menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, clock.millis(), 50U});
    TEST_ASSERT_EQUAL(MenuView::STORAGE_DIAGNOSTICS, menu.getCurrentView());
    menu.render(lcd, clock.millis());
    TEST_ASSERT_TRUE(lcd.hasRenderedTextContaining("Storage Diag"));
    TEST_ASSERT_TRUE(lcd.hasRenderedTextContaining("FS:MOUNT"));
}

void test_storage_write_failure_and_production_restrictions_preserved() {
    MockClock         clock;
    MockKeyValueStore kv;
    MockFileSystem    fs;
    TimeService       timeSvc(clock, &kv);
    StorageManager    mgr(kv, fs, clock, timeSvc);
    kv.init();
    timeSvc.init();
    mgr.init();

    // Inject FS write failure -> reported cleanly in telemetry (never silently ignored)
    fs.setFailWrites(true);
    PersistedWaterLevelRecord wr{};
    wr.sensorType       = SensorType::PRESSURE_HX710;
    wr.measurementValid = true;
    mgr.enqueueWaterLevel(wr, 1U, false);
    TEST_ASSERT_EQUAL(StorageResult::WRITE_FAILED, mgr.flushPendingWrites());
    TEST_ASSERT_EQUAL(StorageResult::WRITE_FAILED, mgr.getTelemetrySnapshot().lastError);

    // Cloud sync checkpoint advances monotonically offline
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, mgr.advanceCloudSyncCheckpoint(15U));
    TEST_ASSERT_EQUAL_UINT32(15U, mgr.getCloudSyncCheckpoint());
    TEST_ASSERT_EQUAL(StorageResult::INVALID_DATA, mgr.advanceCloudSyncCheckpoint(10U));

    // Production safety policy still forbids physical relay & predictive mode
    const DeviceConfigurationRecord& dcfg = mgr.getDeviceConfig();
    TEST_ASSERT_FALSE(dcfg.safetyPolicy.productionPhysicalRelayAllowed);
    TEST_ASSERT_FALSE(dcfg.safetyPolicy.predictiveActivationAllowed);
    TEST_ASSERT_FALSE(dcfg.pumpConfig.predictiveModeEnabled);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_queue_exhaustion_preserves_critical_faults_and_storage_never_blocks_estop);
    RUN_TEST(test_glcd_statistics_and_storage_diagnostics_views);
    RUN_TEST(test_storage_write_failure_and_production_restrictions_preserved);
    return UNITY_END();
}
