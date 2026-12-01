#include <unity.h>

#include "FloatSwitch/FloatSwitchSensor.h"
#include "MockBoardHal.h"
#include "MockConfigurationStorage.h"
#include "PressureHX710/PressureHx710Sensor.h"
#include "PumpController.h"
#include "ResistiveReed/ResistiveReedSensor.h"
#include "SafetyAuthorizer.h"
#include "SensorConfigurationService.h"
#include "SensorManager.h"
#include "mock/SensorSimulation.h"

using namespace tankview;
using namespace tankview::hal;
using namespace tankview::sensors;
using namespace tankview::sensors::sim;
using namespace tankview::storage;
using namespace tankview::safety;
using namespace tankview::pump;
using namespace tankview::config;

void setUp() {}
void tearDown() {}

void test_factory_default_is_float_switch_and_first_boot_does_not_energize_pump() {
    MockClock clock;
    MockGpio gpio;
    MockAdc adc;
    MockHx710Bus hx710;
    MockRelay relay(true, false);
    MockConfigurationStorage storage;
    ProductionSafetyAuthorizer prodSafety;

    PressureHx710Sensor pDrv(1U, hx710, clock);
    ResistiveReedSensor rDrv(2U, adc, clock);
    FloatSwitchSensor fDrv(3U, gpio, clock);
    SensorManager sm(clock);
    sm.attachSensors(&pDrv, &rDrv, &fDrv);

    PumpController pump(relay, clock, sm, prodSafety, true);
    SensorConfigurationService svc(sm, pump, storage);

    const StartupLoadReport rep = svc.loadOrApplyFactoryDefaults();
    TEST_ASSERT_TRUE(rep.usedFactoryDefaults);
    TEST_ASSERT_FALSE(rep.corruptionDetected);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorType::FLOAT_SWITCH),
                            static_cast<uint8_t>(svc.getPrimarySensor()));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorType::NONE),
                            static_cast<uint8_t>(svc.getSecondarySensor()));
    TEST_ASSERT_TRUE(svc.getCurrentConfig().sensorConfig.floatConfig.enabled);
    TEST_ASSERT_FALSE(svc.getCurrentConfig().sensorConfig.reedConfig.enabled);
    TEST_ASSERT_FALSE(svc.getCurrentConfig().sensorConfig.pressureConfig.enabled);
    TEST_ASSERT_FALSE(svc.isInstallationVerified());
    TEST_ASSERT_FALSE(relay.isEnergized());
}

void test_persistence_survives_reboot_avoids_redundant_writes_and_preserves_calibrations() {
    MockClock clock;
    MockGpio gpio;
    MockAdc adc;
    MockHx710Bus hx710;
    MockRelay relay(true, false);
    MockConfigurationStorage storage;
    SimulationSafetyAuthorizer simSafety(true);

    PressureHx710Sensor pDrv(1U, hx710, clock);
    ResistiveReedSensor rDrv(2U, adc, clock);
    FloatSwitchSensor fDrv(3U, gpio, clock);
    SensorManager sm(clock);
    sm.attachSensors(&pDrv, &rDrv, &fDrv);
    PumpController pump(relay, clock, sm, simSafety, false);
    SensorConfigurationService svc(sm, pump, storage);

    svc.loadOrApplyFactoryDefaults();
    const calibration::PressureCalibrationData pCal =
        TankSensorSimulator::makeStandardPressureCal(110000, 1110000, 20000.0f);
    const calibration::ReedCalibrationTable rCal =
        TankSensorSimulator::makeStandard5StepReedTable(true);

    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ConfigServiceResult::OK),
                            static_cast<uint8_t>(svc.updatePressureCalibration(pCal)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ConfigServiceResult::OK),
                            static_cast<uint8_t>(svc.updateReedCalibration(rCal)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ConfigServiceResult::OK),
                            static_cast<uint8_t>(svc.setPrimarySensor(SensorType::PRESSURE_HX710)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ConfigServiceResult::OK),
                            static_cast<uint8_t>(svc.setSecondarySensor(SensorType::FLOAT_SWITCH)));

    // Switch to Reed and back to Pressure -> both calibrations must stay intact!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ConfigServiceResult::OK),
                            static_cast<uint8_t>(svc.setPrimarySensor(SensorType::RESISTIVE_REED)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ConfigServiceResult::OK),
                            static_cast<uint8_t>(svc.setPrimarySensor(SensorType::PRESSURE_HX710)));
    TEST_ASSERT_EQUAL_INT32(110000, svc.getCurrentConfig().sensorConfig.pressureConfig.calibration.zeroPressureRaw);
    TEST_ASSERT_EQUAL_UINT32(5U, static_cast<uint32_t>(svc.getCurrentConfig().sensorConfig.reedConfig.calibration.stepCount));

    // Saving identical blob again must NOT increment flash write counter
    const uint32_t writesBefore = storage.getWriteCount();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(StorageStatus::OK),
                            static_cast<uint8_t>(storage.save(svc.getCurrentConfig())));
    TEST_ASSERT_EQUAL_UINT32(writesBefore, storage.getWriteCount());

    // Simulate power cycle / reboot with fresh service pointing at same storage
    SensorManager sm2(clock);
    sm2.attachSensors(&pDrv, &rDrv, &fDrv);
    PumpController pump2(relay, clock, sm2, simSafety, false);
    SensorConfigurationService svc2(sm2, pump2, storage);

    const StartupLoadReport rebootRep = svc2.loadOrApplyFactoryDefaults();
    TEST_ASSERT_FALSE(rebootRep.usedFactoryDefaults);
    TEST_ASSERT_FALSE(rebootRep.corruptionDetected);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorType::PRESSURE_HX710),
                            static_cast<uint8_t>(svc2.getPrimarySensor()));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorType::FLOAT_SWITCH),
                            static_cast<uint8_t>(svc2.getSecondarySensor()));
    TEST_ASSERT_FALSE(relay.isEnergized());
}

void test_corrupted_storage_and_unsupported_version_restore_safe_defaults() {
    MockClock clock;
    MockGpio gpio;
    MockAdc adc;
    MockHx710Bus hx710;
    MockRelay relay(true, false);
    MockConfigurationStorage storage;
    ProductionSafetyAuthorizer safety;

    PressureHx710Sensor pDrv(1U, hx710, clock);
    ResistiveReedSensor rDrv(2U, adc, clock);
    FloatSwitchSensor fDrv(3U, gpio, clock);
    SensorManager sm(clock);
    sm.attachSensors(&pDrv, &rDrv, &fDrv);
    PumpController pump(relay, clock, sm, safety, true);
    SensorConfigurationService svc(sm, pump, storage);

    svc.loadOrApplyFactoryDefaults();
    svc.setPrimarySensor(SensorType::PRESSURE_HX710);
    storage.injectCorruption();

    const StartupLoadReport corruptRep = svc.loadOrApplyFactoryDefaults();
    TEST_ASSERT_TRUE(corruptRep.corruptionDetected);
    TEST_ASSERT_TRUE(corruptRep.usedFactoryDefaults);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorType::FLOAT_SWITCH),
                            static_cast<uint8_t>(svc.getPrimarySensor()));
    TEST_ASSERT_FALSE(svc.isInstallationVerified());

    // Unsupported schema version
    svc.setPrimarySensor(SensorType::RESISTIVE_REED);
    storage.injectUnsupportedVersion(99U);
    const StartupLoadReport badVerRep = svc.loadOrApplyFactoryDefaults();
    TEST_ASSERT_TRUE(badVerRep.corruptionDetected);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorType::FLOAT_SWITCH),
                            static_cast<uint8_t>(svc.getPrimarySensor()));
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_factory_default_is_float_switch_and_first_boot_does_not_energize_pump);
    RUN_TEST(test_persistence_survives_reboot_avoids_redundant_writes_and_preserves_calibrations);
    RUN_TEST(test_corrupted_storage_and_unsupported_version_restore_safe_defaults);
    return UNITY_END();
}
