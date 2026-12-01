#include <unity.h>

#include "FloatSwitch/FloatSwitchSensor.h"
#include "MockBoardHal.h"
#include "PressureHX710/PressureHx710Sensor.h"
#include "PumpController.h"
#include "ResistiveReed/ResistiveReedSensor.h"
#include "SafetyAuthorizer.h"
#include "SensorManager.h"
#include "mock/SensorSimulation.h"

using namespace tankview;
using namespace tankview::hal;
using namespace tankview::sensors;
using namespace tankview::sensors::sim;
using namespace tankview::safety;
using namespace tankview::pump;

void setUp() {}
void tearDown() {}

void test_float_cable_hysteresis_and_fixed_high_level_limitations() {
    MockClock clock;
    MockGpio gpio;
    MockAdc adc;
    MockHx710Bus hx710;
    MockRelay relay(true, false);
    SimulationSafetyAuthorizer safety(true);

    TankSensorSimulator sim(clock, gpio, adc, hx710);
    sim.setLevelPercent(20.0f);  // Float inactive -> cable hysteresis fill demand!
    sim.applyToHardwareMocks(0U);

    FloatSwitchSensor fDrv(3U, gpio, clock, MeasurementSource::MEASURED);
    SensorManager sm(clock);
    sm.attachSensors(nullptr, nullptr, &fDrv);

    SensorSystemConfiguration sc = SensorSystemConfiguration::createFactoryDefault();
    sc.installationVerified      = true;
    sm.configure(sc);
    sm.init();

    PumpController pump(relay, clock, sm, safety, false);
    pump.setInstallationVerified(true);
    PumpConfiguration pcfg     = PumpConfiguration::createSafeDefault();
    pcfg.minRestartIntervalSec = 5UL;
    pcfg.startConfirmMs        = 200UL;
    pcfg.stopConfirmMs         = 0UL;
    TEST_ASSERT_TRUE(pump.init(pcfg, PumpMode::AUTOMATIC, 1U));

    // Advance past boot cooldown + start confirmation -> AUTO pump starts on cable float demand
    clock.advanceMs(6000UL);
    sm.poll();
    pump.tick();
    clock.advanceMs(300UL);
    sm.poll();
    pump.tick();
    TEST_ASSERT_TRUE(pump.isRelayCommandedOn());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpState::RUNNING),
                            static_cast<uint8_t>(pump.getState()));

    // Tank fills to float stop position (92%) -> pump stops with FLOAT_SWITCH_STOP
    sim.setLevelPercent(92.0f);
    sim.applyToHardwareMocks(1U);
    sm.poll();
    clock.advanceMs(100UL);
    sm.poll();
    pump.tick();
    TEST_ASSERT_FALSE(pump.isRelayCommandedOn());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpStopReason::FLOAT_SWITCH_STOP),
                            static_cast<uint8_t>(pump.getLastStopReason()));

    // Verify float session did NOT invent start/end water-level percentages!
    const PumpSessionRecord* rec = pump.getSessionHistory().latest(0U);
    TEST_ASSERT_NOT_NULL(rec);
    TEST_ASSERT_FALSE(rec->startLevelPct.hasValue());
    TEST_ASSERT_FALSE(rec->endLevelPct.hasValue());
    TEST_ASSERT_TRUE(rec->startFloatActive.hasValue());
    TEST_ASSERT_TRUE(rec->endFloatActive.hasValue());

    // Now configure FIXED_HIGH_LEVEL float switch -> inactive state MUST NOT trigger auto start!
    sc.floatConfig.controlMode = FloatControlMode::FIXED_HIGH_LEVEL;
    sm.configure(sc);
    sm.init();
    sim.setLevelPercent(20.0f);
    sim.applyToHardwareMocks(2U);
    clock.advanceMs(7000UL);
    for (int i = 0; i < 5; ++i) {
        clock.advanceMs(200UL);
        sm.poll();
        pump.tick();
    }
    TEST_ASSERT_FALSE(pump.isRelayCommandedOn());
}

void test_reed_conservative_bounds_and_unresolvable_threshold_rejection() {
    calibration::ReedCalibrationTable rCal = TankSensorSimulator::makeStandard5StepReedTable(true);
    PumpConfiguration badCfg               = PumpConfiguration::createSafeDefault();
    badCfg.autoStartThresholdPct           = 5.0f;  // Step 0 maxLevelPercent = 12.5% -> unresolvable!
    badCfg.autoStopThresholdPct            = 90.0f;
    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(PumpConfigError::UNRESOLVABLE_REED_THRESHOLDS),
        static_cast<uint8_t>(badCfg.validateForSensor(SensorType::RESISTIVE_REED,
                                                      FloatSwitchConfig::createDefaultDisabled(),
                                                      &rCal)));

    MockClock clock;
    MockGpio gpio;
    MockAdc adc;
    MockHx710Bus hx710;
    MockRelay relay(true, false);
    SimulationSafetyAuthorizer safety(true);

    TankSensorSimulator sim(clock, gpio, adc, hx710);
    sim.setLevelPercent(0.0f);  // Step 0: [0%, 12.5%] -> max <= 25% start threshold!
    sim.applyToHardwareMocks(0U);

    ResistiveReedSensor rDrv(2U, adc, clock, MeasurementSource::MEASURED);
    SensorManager sm(clock);
    sm.attachSensors(nullptr, &rDrv, nullptr);

    SensorSystemConfiguration sc = SensorSystemConfiguration::createUnconfigured();
    sc.primaryType               = SensorType::RESISTIVE_REED;
    sc.tankConfig                = tank::TankConfiguration::createVerticalCylinder(2.0f, 2000.0f);
    sc.reedConfig.enabled        = true;
    sc.reedConfig.sampleIntervalMs = 100U;
    sc.reedConfig.medianWindow   = 1U;
    sc.reedConfig.averageWindow  = 1U;
    sc.reedConfig.stepDebounceSamples = 1U;
    sc.reedConfig.calibration    = rCal;
    sm.configure(sc);
    sm.init();

    PumpController pump(relay, clock, sm, safety, false);
    pump.setInstallationVerified(true);
    PumpConfiguration pcfg     = PumpConfiguration::createSafeDefault();
    pcfg.autoStartThresholdPct = 25.0f;
    pcfg.autoStopThresholdPct  = 85.0f;
    pcfg.minRestartIntervalSec = 5UL;
    pcfg.startConfirmMs        = 200UL;
    pcfg.stopConfirmMs         = 0UL;
    TEST_ASSERT_TRUE(pump.init(pcfg, PumpMode::AUTOMATIC, 1U));

    clock.advanceMs(6000UL);
    for (int i = 0; i < 6; ++i) {
        clock.advanceMs(150UL);
        sm.poll();
        pump.tick();
    }
    TEST_ASSERT_TRUE(pump.isRelayCommandedOn());

    // Step 3 has interval [62.5%, 87.5%] -> upper bound 87.5% >= 85% -> conservative stop!
    sim.setLevelPercent(75.0f);
    sim.applyToHardwareMocks(1U);
    for (int i = 0; i < 4; ++i) {
        clock.advanceMs(150UL);
        sm.poll();
        pump.tick();
    }
    TEST_ASSERT_FALSE(pump.isRelayCommandedOn());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpStopReason::TARGET_LEVEL_REACHED),
                            static_cast<uint8_t>(pump.getLastStopReason()));
}

void test_pressure_auto_supplementary_float_override_and_sensor_failure_stop() {
    MockClock clock;
    MockGpio gpio;
    MockAdc adc;
    MockHx710Bus hx710;
    MockRelay relay(true, false);
    SimulationSafetyAuthorizer safety(true);

    TankSensorSimulator sim(clock, gpio, adc, hx710);
    sim.setLevelPercent(20.0f);
    sim.applyToHardwareMocks(0U);

    PressureHx710Sensor pDrv(1U, hx710, clock, MeasurementSource::MEASURED);
    FloatSwitchSensor fDrv(3U, gpio, clock, MeasurementSource::MEASURED);
    SensorManager sm(clock);
    sm.attachSensors(&pDrv, nullptr, &fDrv);

    SensorSystemConfiguration sc        = SensorSystemConfiguration::createUnconfigured();
    sc.primaryType                      = SensorType::PRESSURE_HX710;
    sc.thresholdType                    = SensorType::FLOAT_SWITCH;
    sc.tankConfig                       = tank::TankConfiguration::createVerticalCylinder(2.0f, 2000.0f);
    sc.pressureConfig.enabled           = true;
    sc.pressureConfig.sampleIntervalMs  = 100U;
    sc.pressureConfig.dataReadyTimeoutMs = 300U;
    sc.pressureConfig.medianWindow      = 1U;
    sc.pressureConfig.calibration       = TankSensorSimulator::makeStandardPressureCal();
    sc.floatConfig.enabled              = true;
    sc.floatConfig.controlMode          = FloatControlMode::SUPPLEMENTARY;
    sc.floatConfig.thresholdLevelPct    = 90.0f;
    sm.configure(sc);
    sm.init();

    PumpController pump(relay, clock, sm, safety, false);
    pump.setInstallationVerified(true);
    PumpConfiguration pcfg     = PumpConfiguration::createSafeDefault();
    pcfg.autoStartThresholdPct = 25.0f;
    pcfg.autoStopThresholdPct  = 90.0f;
    pcfg.minRestartIntervalSec = 5UL;
    pcfg.startConfirmMs        = 200UL;
    pcfg.stopConfirmMs         = 1000UL;
    TEST_ASSERT_TRUE(pump.init(pcfg, PumpMode::AUTOMATIC, 1U));

    clock.advanceMs(6000UL);
    for (int i = 0; i < 4; ++i) {
        clock.advanceMs(150UL);
        sm.poll();
        pump.tick();
    }
    TEST_ASSERT_TRUE(pump.isRelayCommandedOn());

    // Supplementary high-level float triggers even while pressure still reads 20% ->
    // valid high-level stop MUST override immediately without waiting stopConfirmMs!
    gpio.setInputLevel(39, false);  // Active LOW float tripped
    sm.poll();
    clock.advanceMs(60UL);
    sm.poll();
    pump.tick();
    TEST_ASSERT_FALSE(pump.isRelayCommandedOn());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpStopReason::FLOAT_SWITCH_STOP),
                            static_cast<uint8_t>(pump.getLastStopReason()));

    // Clear float, wait cooldown, restart, then disconnect pressure -> safe stop on sensor failure
    gpio.setInputLevel(39, true);
    clock.advanceMs(6000UL);
    for (int i = 0; i < 4; ++i) {
        clock.advanceMs(150UL);
        sm.poll();
        pump.tick();
    }
    TEST_ASSERT_TRUE(pump.isRelayCommandedOn());

    sim.setPressureDisconnected(true);
    // Also remove threshold float so no sensor remains valid (sensorless)
    sc.thresholdType = SensorType::NONE;
    sm.configure(sc);
    sm.init();
    clock.advanceMs(400UL);
    sm.poll();
    pump.tick();
    TEST_ASSERT_FALSE(pump.isRelayCommandedOn());
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_float_cable_hysteresis_and_fixed_high_level_limitations);
    RUN_TEST(test_reed_conservative_bounds_and_unresolvable_threshold_rejection);
    RUN_TEST(test_pressure_auto_supplementary_float_override_and_sensor_failure_stop);
    return UNITY_END();
}
