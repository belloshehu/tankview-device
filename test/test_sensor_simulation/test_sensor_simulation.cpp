#include <unity.h>

#include "DisplayManager.h"
#include "FloatSwitch/FloatSwitchSensor.h"
#include "MockBoardHal.h"
#include "MockGraphicalDisplay.h"
#include "Phase3SensorDemoScreen.h"
#include "PressureHX710/PressureHx710Sensor.h"
#include "ResistiveReed/ResistiveReedSensor.h"
#include "SensorManager.h"
#include "SensorSerialDiagnostics.h"
#include "mock/SensorSimulation.h"

using namespace tankview;
using namespace tankview::hal;
using namespace tankview::sensors;
using namespace tankview::sensors::sim;
using namespace tankview::display;
using namespace tankview::diagnostics;

namespace {
uint32_t gSerialLineCount = 0U;
void countSerialLine(const char* line) {
    if (line != nullptr) {
        ++gSerialLineCount;
    }
}
}  // namespace

void setUp() { gSerialLineCount = 0U; }
void tearDown() {}

void test_simulation_filling_draining_disagreement_and_recovery() {
    MockClock clock;
    MockGpio gpio;
    MockAdc adc;
    MockHx710Bus hx710;

    TankSensorSimulator sim(clock, gpio, adc, hx710);
    sim.setTankHeightMeters(2.0f);
    sim.setLevelPercent(25.0f);
    sim.applyToHardwareMocks(0U);

    PressureHx710Sensor pressure(1U, hx710, clock, MeasurementSource::SIMULATED);
    ResistiveReedSensor reed(2U, adc, clock, MeasurementSource::SIMULATED);
    FloatSwitchSensor floatSw(3U, gpio, clock, MeasurementSource::SIMULATED);

    SensorManager mgr(clock);
    mgr.attachSensors(&pressure, &reed, &floatSw);

    SensorSystemConfiguration cfg       = SensorSystemConfiguration::createUnconfigured();
    cfg.allowSimulatedSource            = true;
    cfg.primaryType                     = SensorType::PRESSURE_HX710;
    cfg.secondaryType                   = SensorType::RESISTIVE_REED;
    cfg.thresholdType                   = SensorType::FLOAT_SWITCH;
    cfg.tankConfig                      = tank::TankConfiguration::createVerticalCylinder(2.0f, 2000.0f);
    cfg.pressureConfig.enabled          = true;
    cfg.pressureConfig.sampleIntervalMs = 100U;
    cfg.pressureConfig.medianWindow     = 3U;
    cfg.pressureConfig.ewmaAlpha        = 0.7f;
    cfg.pressureConfig.calibration      = TankSensorSimulator::makeStandardPressureCal();
    cfg.reedConfig.enabled              = true;
    cfg.reedConfig.sampleIntervalMs     = 100U;
    cfg.reedConfig.medianWindow         = 3U;
    cfg.reedConfig.averageWindow        = 1U;
    cfg.reedConfig.calibration          = TankSensorSimulator::makeStandard5StepReedTable(true);
    cfg.floatConfig.enabled             = true;
    cfg.floatConfig.thresholdLevelPct   = 90.0f;

    TEST_ASSERT_TRUE(mgr.configure(cfg));
    TEST_ASSERT_TRUE(mgr.init());

    // Simulate normal tank filling from 25% -> 75%
    for (uint32_t i = 0U; i < 10U; ++i) {
        sim.step(200U, 5.0f, i);
        mgr.poll();
    }
    TEST_ASSERT_TRUE(mgr.getActiveMeasurement().measurementValid);
    TEST_ASSERT_GREATER_THAN_FLOAT(60.0f, mgr.getActiveMeasurement().waterLevelPct.value);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ConsistencyStatus::CONSISTENT),
                            static_cast<uint8_t>(mgr.getConsistencyReport().status));

    // Simulate draining 75% -> 45%
    for (uint32_t i = 0U; i < 6U; ++i) {
        sim.step(200U, -5.0f, i);
        mgr.poll();
    }
    TEST_ASSERT_LESS_THAN_FLOAT(55.0f, mgr.getActiveMeasurement().waterLevelPct.value);

    // Inject pressure bias drift (+53% -> pressure ~98%) and let median/noise/recovery settle
    // so pressure outputs a steady valid ~98% while reed stays 50% and float stays <90%.
    // 3-sensor consistency then confirms discrepancy and identifies PRIMARY as culprit.
    sim.setPressureBiasPct(53.0f);
    for (uint32_t i = 1U; i <= 24U; ++i) {
        sim.step(500U, 0.0f, i);
        mgr.poll();
    }
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ConsistencyStatus::DISCREPANCY_CONFIRMED),
                            static_cast<uint8_t>(mgr.getConsistencyReport().status));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorSlot::PRIMARY),
                            static_cast<uint8_t>(mgr.getConsistencyReport().suspectedCulprit));
}

void test_glcd_sensor_demo_screen_and_rate_limited_serial_diagnostics() {
    MockClock clock;
    MockGpio gpio;
    MockAdc adc;
    MockHx710Bus hx710;
    MockGraphicalDisplay lcd;
    TEST_ASSERT_TRUE(lcd.init());

    TankSensorSimulator sim(clock, gpio, adc, hx710);
    sim.setLevelPercent(50.0f);
    sim.applyToHardwareMocks(0U);

    PressureHx710Sensor pressure(1U, hx710, clock, MeasurementSource::SIMULATED);
    FloatSwitchSensor floatSw(3U, gpio, clock, MeasurementSource::SIMULATED);
    SensorManager mgr(clock);
    mgr.attachSensors(&pressure, nullptr, &floatSw);

    Phase3SensorDemoScreen screen(mgr);
    DisplayManager displayMgr(lcd, clock);
    displayMgr.registerScreen(&screen);

    // 1. Sensorless / unconfigured display renders LEVEL UNKNOWN
    TEST_ASSERT_TRUE(mgr.configure(SensorSystemConfiguration::createUnconfigured()));
    TEST_ASSERT_TRUE(mgr.init());
    mgr.poll();
    TEST_ASSERT_TRUE(displayMgr.tick());
    TEST_ASSERT_TRUE(lcd.hasRenderedTextContaining("LVL: UNKNOWN"));
    TEST_ASSERT_TRUE(lcd.hasRenderedTextContaining("PUMP: OFF"));

    // 2. Uncalibrated HX710B pressure displays CAL REQUIRED + raw ADC
    SensorSystemConfiguration uncalCfg       = SensorSystemConfiguration::createUnconfigured();
    uncalCfg.allowSimulatedSource            = true;
    uncalCfg.primaryType                     = SensorType::PRESSURE_HX710;
    uncalCfg.pressureConfig.enabled          = true;
    uncalCfg.pressureConfig.sampleIntervalMs = 100U;
    uncalCfg.pressureConfig.medianWindow     = 1U;
    TEST_ASSERT_TRUE(mgr.configure(uncalCfg));
    TEST_ASSERT_TRUE(mgr.init());
    clock.advanceMs(250U);
    mgr.poll();
    displayMgr.forceRefresh();
    TEST_ASSERT_TRUE(displayMgr.tick());
    TEST_ASSERT_TRUE(lcd.hasRenderedTextContaining("CAL REQUIRED"));
    TEST_ASSERT_TRUE(lcd.hasRenderedTextContaining("ADC:"));

    // 3. Float-switch-only configuration displays threshold status without inventing %
    SensorSystemConfiguration floatOnly       = SensorSystemConfiguration::createUnconfigured();
    floatOnly.allowSimulatedSource            = true;
    floatOnly.primaryType                     = SensorType::FLOAT_SWITCH;
    floatOnly.floatConfig.enabled             = true;
    floatOnly.floatConfig.thresholdLevelPct   = 90.0f;
    TEST_ASSERT_TRUE(mgr.configure(floatOnly));
    TEST_ASSERT_TRUE(mgr.init());
    clock.advanceMs(250U);
    mgr.poll();
    displayMgr.forceRefresh();
    TEST_ASSERT_TRUE(displayMgr.tick());
    TEST_ASSERT_TRUE(lcd.hasRenderedTextContaining("THR:<90%"));
    TEST_ASSERT_TRUE(lcd.hasRenderedTextContaining("BINARY FLOAT"));

    // 4. Rate-limited serial diagnostics emit once per interval and skip in between
    SensorSerialDiagnostics diag(2000UL);
    TEST_ASSERT_TRUE(diag.emitIfDue(mgr, 1000U, countSerialLine));
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(2U, gSerialLineCount);
    const uint32_t afterFirst = gSerialLineCount;
    TEST_ASSERT_FALSE(diag.emitIfDue(mgr, 2000U, countSerialLine));
    TEST_ASSERT_EQUAL_UINT32(afterFirst, gSerialLineCount);
    TEST_ASSERT_TRUE(diag.emitIfDue(mgr, 3100U, countSerialLine));
    TEST_ASSERT_GREATER_THAN_UINT32(afterFirst, gSerialLineCount);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_simulation_filling_draining_disagreement_and_recovery);
    RUN_TEST(test_glcd_sensor_demo_screen_and_rate_limited_serial_diagnostics);
    return UNITY_END();
}
