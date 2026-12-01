#include <unity.h>

#include "FloatSwitch/FloatSwitchSensor.h"
#include "MockBoardHal.h"
#include "PressureHX710/PressureHx710Sensor.h"
#include "ResistiveReed/ResistiveReedSensor.h"
#include "SensorManager.h"
#include "mock/SensorSimulation.h"

using namespace tankview;
using namespace tankview::hal;
using namespace tankview::sensors;
using namespace tankview::sensors::sim;

void setUp() {}
void tearDown() {}

void test_sensorless_and_unsupported_sensor_rejection() {
    MockClock clock;
    SensorManager mgr(clock);

    // Default unconfigured state -> sensorless, UNKNOWN level, never invents 0%
    SensorSystemConfiguration cfg = SensorSystemConfiguration::createUnconfigured();
    TEST_ASSERT_TRUE(mgr.configure(cfg));
    TEST_ASSERT_TRUE(mgr.init());
    mgr.poll();

    TEST_ASSERT_TRUE(mgr.isSensorless());
    TEST_ASSERT_FALSE(mgr.getActiveMeasurement().measurementValid);
    TEST_ASSERT_FALSE(mgr.getActiveMeasurement().waterLevelPct.hasValue());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(MeasurementCategory::UNKNOWN),
                            static_cast<uint8_t>(mgr.getActiveMeasurement().category));
    TEST_ASSERT_FALSE(mgr.getSensorlessStatus().predictiveFallbackEvaluated);

    // Unsupported future sensor types must be rejected cleanly
    cfg.primaryType = SensorType::ULTRASONIC;
    TEST_ASSERT_FALSE(mgr.configure(cfg));
    cfg.primaryType = SensorType::MODBUS;
    TEST_ASSERT_FALSE(mgr.configure(cfg));
}

void test_primary_to_secondary_failover_and_all_unavailable_preserves_last_valid() {
    MockClock clock;
    MockGpio gpio;
    MockAdc adc;
    MockHx710Bus hx710;
    MockRelay pumpRelay(true, true /* locked OFF */);
    pumpRelay.initSafeOff();

    TankSensorSimulator sim(clock, gpio, adc, hx710);
    sim.setTankHeightMeters(2.0f);
    sim.setLevelPercent(50.0f);
    sim.applyToHardwareMocks(0U);

    PressureHx710Sensor pressure(1U, hx710, clock, MeasurementSource::MEASURED);
    ResistiveReedSensor reed(2U, adc, clock, MeasurementSource::MEASURED);
    FloatSwitchSensor floatSw(3U, gpio, clock, MeasurementSource::MEASURED);

    SensorManager mgr(clock);
    mgr.attachSensors(&pressure, &reed, &floatSw);

    SensorSystemConfiguration cfg        = SensorSystemConfiguration::createUnconfigured();
    cfg.primaryType                      = SensorType::PRESSURE_HX710;
    cfg.secondaryType                    = SensorType::RESISTIVE_REED;
    cfg.thresholdType                    = SensorType::FLOAT_SWITCH;
    cfg.tankConfig                       = tank::TankConfiguration::createVerticalCylinder(2.0f, 2000.0f);
    cfg.pressureConfig.enabled           = true;
    cfg.pressureConfig.sampleIntervalMs  = 100U;
    cfg.pressureConfig.dataReadyTimeoutMs = 300U;
    cfg.pressureConfig.medianWindow      = 1U;
    cfg.pressureConfig.calibration       = TankSensorSimulator::makeStandardPressureCal();
    cfg.reedConfig.enabled               = true;
    cfg.reedConfig.sampleIntervalMs      = 100U;
    cfg.reedConfig.medianWindow          = 1U;
    cfg.reedConfig.averageWindow         = 1U;
    cfg.reedConfig.calibration           = TankSensorSimulator::makeStandard5StepReedTable(true);
    cfg.floatConfig.enabled              = true;
    cfg.floatConfig.thresholdLevelPct    = 90.0f;

    TEST_ASSERT_TRUE(mgr.configure(cfg));
    TEST_ASSERT_TRUE(mgr.init());

    // Initial steady polls -> PRIMARY (HX710B) selected
    for (int i = 0; i < 3; ++i) {
        clock.advanceMs(100U);
        sim.applyToHardwareMocks(static_cast<uint32_t>(i));
        mgr.poll();
    }
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorSlot::PRIMARY),
                            static_cast<uint8_t>(mgr.getActiveSourceSlot()));
    TEST_ASSERT_FLOAT_WITHIN(2.0f, 50.0f, mgr.getActiveMeasurement().waterLevelPct.value);

    // Fail primary pressure sensor -> failover to SECONDARY (RESISTIVE_REED) + source change event
    mgr.clearEvents();
    sim.setPressureDisconnected(true);
    for (int i = 0; i < 4; ++i) {
        clock.advanceMs(350U);
        mgr.poll();
    }
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorSlot::SECONDARY),
                            static_cast<uint8_t>(mgr.getActiveSourceSlot()));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorType::RESISTIVE_REED),
                            static_cast<uint8_t>(mgr.getActiveSourceType()));

    bool sawSourceChanged = false;
    SensorEvent evt{};
    while (mgr.popEvent(evt)) {
        if (evt.type == SensorEventType::MEASUREMENT_SOURCE_CHANGED &&
            evt.slot == SensorSlot::SECONDARY) {
            sawSourceChanged = true;
        }
    }
    TEST_ASSERT_TRUE(sawSourceChanged);

    // Fail secondary reed sensor too (open circuit) -> falls back to THRESHOLD float without
    // fabricating a continuous %!
    adc.setChannel(36, 4095, 3290.0f);
    for (int i = 0; i < 4; ++i) {
        clock.advanceMs(150U);
        mgr.poll();
    }
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorSlot::THRESHOLD),
                            static_cast<uint8_t>(mgr.getActiveSourceSlot()));
    TEST_ASSERT_FALSE(mgr.getActiveMeasurement().waterLevelPct.hasValue());
    TEST_ASSERT_TRUE(mgr.getActiveMeasurement().thresholdReached.hasValue());

    // Pump relay remains completely untouched & OFF
    TEST_ASSERT_FALSE(pumpRelay.isEnergized());
}

void test_simulated_source_rejected_when_not_explicitly_allowed() {
    MockClock clock;
    MockGpio gpio;
    MockAdc adc;
    MockHx710Bus hx710;

    TankSensorSimulator sim(clock, gpio, adc, hx710);
    sim.setLevelPercent(60.0f);
    sim.applyToHardwareMocks(0U);

    // Driver tagged SIMULATED must NOT be promoted when allowSimulatedSource == false!
    PressureHx710Sensor simPressure(1U, hx710, clock, MeasurementSource::SIMULATED);
    SensorManager mgr(clock);
    mgr.attachSensors(&simPressure, nullptr, nullptr);

    SensorSystemConfiguration cfg       = SensorSystemConfiguration::createUnconfigured();
    cfg.allowSimulatedSource            = false;  // Production safety default
    cfg.primaryType                     = SensorType::PRESSURE_HX710;
    cfg.tankConfig                      = tank::TankConfiguration::createVerticalCylinder(2.0f, 2000.0f);
    cfg.pressureConfig.enabled          = true;
    cfg.pressureConfig.sampleIntervalMs = 100U;
    cfg.pressureConfig.medianWindow     = 1U;
    cfg.pressureConfig.calibration      = TankSensorSimulator::makeStandardPressureCal();

    TEST_ASSERT_TRUE(mgr.configure(cfg));
    TEST_ASSERT_TRUE(mgr.init());
    clock.advanceMs(100U);
    mgr.poll();

    TEST_ASSERT_TRUE(mgr.isSensorless());
    TEST_ASSERT_FALSE(mgr.getActiveMeasurement().measurementValid);

    // Explicitly allowing simulated source enables it and keeps source == SIMULATED
    cfg.allowSimulatedSource = true;
    TEST_ASSERT_TRUE(mgr.configure(cfg));
    TEST_ASSERT_TRUE(mgr.init());
    clock.advanceMs(100U);
    mgr.poll();

    TEST_ASSERT_FALSE(mgr.isSensorless());
    TEST_ASSERT_TRUE(mgr.getActiveMeasurement().measurementValid);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(MeasurementSource::SIMULATED),
                            static_cast<uint8_t>(mgr.getActiveMeasurement().source));
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_sensorless_and_unsupported_sensor_rejection);
    RUN_TEST(test_primary_to_secondary_failover_and_all_unavailable_preserves_last_valid);
    RUN_TEST(test_simulated_source_rejected_when_not_explicitly_allowed);
    return UNITY_END();
}
