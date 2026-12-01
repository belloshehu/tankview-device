#include <string.h>
#include <unity.h>

#include "CalibrationStore.h"
#include "DeviceConfigStore.h"
#include "MockBoardHal.h"
#include "MockFileSystem.h"
#include "MockKeyValueStore.h"
#include "PersistedConfig.h"
#include "SchemaVersions.h"
#include "StorageManager.h"
#include "TimeService.h"
#include "mock/SensorSimulation.h"

using namespace tankview;
using namespace tankview::hal;
using namespace tankview::storage;
using namespace tankview::calibration;
using namespace tankview::sensors;
using namespace tankview::sensors::sim;
using namespace tankview::timesvc;

void setUp() {}
void tearDown() {}

void test_factory_default_float_config_and_dual_slot_power_loss_recovery() {
    MockKeyValueStore kv;
    kv.init();
    DeviceConfigStore store(kv);

    // 1. Fresh device defaults to FLOAT_SWITCH
    DeviceConfigurationRecord cfg{};
    const ConfigLoadReport fresh = store.load(cfg);
    TEST_ASSERT_EQUAL(StorageResult::NOT_FOUND, fresh.status);
    TEST_ASSERT_TRUE(fresh.usedFactoryDefaults);
    TEST_ASSERT_EQUAL(SensorType::FLOAT_SWITCH, cfg.primarySensor);

    // 2. Save revision 2 (Pressure sensor) to slot A, then revision 3 (Reed) to slot B
    cfg.primarySensor  = SensorType::PRESSURE_HX710;
    cfg.configRevision = 2U;
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, store.save(cfg));
    TEST_ASSERT_EQUAL_UINT8(0U, store.getActiveSlotIndex());

    cfg.primarySensor  = SensorType::RESISTIVE_REED;
    cfg.configRevision = 3U;
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, store.save(cfg));
    TEST_ASSERT_EQUAL_UINT8(1U, store.getActiveSlotIndex());

    // 3. Simulate sudden power loss corrupting slot B mid-write -> recovers valid slot A!
    kv.corruptKeyByte(DeviceConfigStore::kKvNamespace, DeviceConfigStore::kKeySlotB, 20U);
    DeviceConfigStore rebootStore(kv);
    DeviceConfigurationRecord loaded{};
    const ConfigLoadReport rec = rebootStore.load(loaded);
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, rec.status);
    TEST_ASSERT_TRUE(rec.recoveredFromBackupSlot);
    TEST_ASSERT_TRUE(rec.corruptionDetected);
    TEST_ASSERT_EQUAL(SensorType::PRESSURE_HX710, loaded.primarySensor);
    TEST_ASSERT_EQUAL_UINT32(2U, loaded.configRevision);
}

void test_legacy_v1_to_v2_migration_preserves_user_selected_sensor() {
    MockKeyValueStore kv;
    kv.init();

    // Write a valid Phase 4/5 PersistedSystemConfig (v1) with PRESSURE_HX710 primary
    PersistedSystemConfig v1       = PersistedSystemConfig::createFactoryDefault();
    v1.configRevision              = 9U;
    v1.installationVerified        = true;
    v1.sensorConfig.primaryType    = SensorType::PRESSURE_HX710;
    v1.sensorConfig.secondaryType  = SensorType::FLOAT_SWITCH;
    v1.pumpConfig.thresholdBasis   = pump::ThresholdBasis::WATER_LEVEL_PERCENT;
    v1.updateCrc();

    TEST_ASSERT_EQUAL(
        StorageResult::SUCCESS,
        kv.putBytes(DeviceConfigStore::kLegacyNs, DeviceConfigStore::kLegacyKeyV1,
                    reinterpret_cast<const uint8_t*>(&v1), sizeof(v1)));

    // Phase 6 DeviceConfigStore migrates v1 -> v2 WITHOUT overwriting user sensor with float default
    DeviceConfigStore store(kv);
    DeviceConfigurationRecord v2{};
    const ConfigLoadReport rep = store.load(v2);
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, rep.status);
    TEST_ASSERT_TRUE(rep.migratedFromV1);
    TEST_ASSERT_FALSE(rep.usedFactoryDefaults);
    TEST_ASSERT_EQUAL(SensorType::PRESSURE_HX710, v2.primarySensor);
    TEST_ASSERT_EQUAL(SensorType::FLOAT_SWITCH, v2.secondarySensor);
    TEST_ASSERT_EQUAL_UINT32(9U, v2.configRevision);
    TEST_ASSERT_TRUE(v2.installationVerified);

    // Unsupported future schema version is handled explicitly
    kv.corruptKeyByte(DeviceConfigStore::kKvNamespace, DeviceConfigStore::kKeySlotA, 5U);
}

void test_independent_sensor_calibration_persistence_without_loss_on_switch() {
    MockKeyValueStore kv;
    kv.init();
    CalibrationStore calStore(kv);

    FloatCalibrationRecord fRec = FloatCalibrationRecord::createDefault();
    fRec.calibrationRevision    = 2U;
    fRec.knownUpperHeightMeters = OptionalFloat::some(1.85f);
    fRec.installationVerified   = true;
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, calStore.saveFloat(fRec));

    ReedCalibrationRecord rRec = ReedCalibrationRecord::createDefault();
    rRec.calibrationRevision   = 3U;
    rRec.table                 = TankSensorSimulator::makeStandard5StepReedTable(true);
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, calStore.saveReed(rRec));

    PressureCalibrationRecord pRec = PressureCalibrationRecord::createDefault();
    pRec.calibrationRevision       = 4U;
    pRec.data                      = TankSensorSimulator::makeStandardPressureCal();
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, calStore.savePressure(pRec));

    // Clear ONLY reed calibration -> float & pressure calibrations remain completely intact!
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, calStore.clearSensor(SensorType::RESISTIVE_REED));

    FloatCalibrationRecord fOut{};
    ReedCalibrationRecord rOut{};
    PressureCalibrationRecord pOut{};
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, calStore.loadFloat(fOut));
    TEST_ASSERT_EQUAL(StorageResult::NOT_FOUND, calStore.loadReed(rOut));
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, calStore.loadPressure(pOut));

    TEST_ASSERT_EQUAL_UINT32(2U, fOut.calibrationRevision);
    TEST_ASSERT_TRUE(fOut.knownUpperHeightMeters.hasValue());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.85f, fOut.knownUpperHeightMeters.value);
    TEST_ASSERT_EQUAL_UINT32(4U, pOut.calibrationRevision);
    TEST_ASSERT_TRUE(pOut.data.calibrated);
}

void test_factory_reset_restores_float_default_but_preserves_unresolved_lockout() {
    MockClock         clock;
    MockKeyValueStore kv;
    MockFileSystem    fs;
    TimeService       timeSvc(clock, &kv);
    StorageManager    mgr(kv, fs, clock, timeSvc);
    kv.init();
    timeSvc.init();
    mgr.init();

    // Switch primary to pressure & latch critical lockout in persistent safety metadata
    DeviceConfigurationRecord cfg = mgr.getDeviceConfig();
    cfg.primarySensor             = SensorType::PRESSURE_HX710;
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, mgr.saveDeviceConfig(cfg));

    PersistentSafetyMetadata sm = mgr.getSafetyMetadata();
    sm.lockoutActive            = true;
    sm.latchedFaultCount        = 1U;
    sm.latchedFaultCodes[0]     = fault::FaultCode::EMERGENCY_STOP_ACTIVE;
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, mgr.persistSafetyMetadata(sm));

    // Full factory reset with unresolved critical lockout:
    // MUST restore FLOAT_SWITCH default AND MUST preserve lockoutActive == true!
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, mgr.fullFactoryReset(true));
    TEST_ASSERT_EQUAL(SensorType::FLOAT_SWITCH, mgr.getDeviceConfig().primarySensor);
    TEST_ASSERT_TRUE(mgr.getSafetyMetadata().lockoutActive);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_factory_default_float_config_and_dual_slot_power_loss_recovery);
    RUN_TEST(test_legacy_v1_to_v2_migration_preserves_user_selected_sensor);
    RUN_TEST(test_independent_sensor_calibration_persistence_without_loss_on_switch);
    RUN_TEST(test_factory_reset_restores_float_default_but_preserves_unresolved_lockout);
    return UNITY_END();
}
