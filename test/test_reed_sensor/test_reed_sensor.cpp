#include <unity.h>

#include "MockBoardHal.h"
#include "ResistiveReed/ResistiveReedSensor.h"
#include "TankModel.h"
#include "mock/SensorSimulation.h"

using namespace tankview;
using namespace tankview::hal;
using namespace tankview::sensors;
using namespace tankview::sensors::sim;

void setUp() {}
void tearDown() {}

void test_reed_uncalibrated_reports_raw_and_calibration_required() {
    MockAdc adc;
    MockClock clock;
    ResistiveReedSensor reed(2U, adc, clock);

    ResistiveReedConfig cfg = ResistiveReedConfig::createDefaultDisabled();
    cfg.enabled             = true;
    cfg.adcPin              = 36;
    cfg.sampleIntervalMs    = 100U;
    TEST_ASSERT_TRUE(reed.configure(cfg));
    TEST_ASSERT_TRUE(reed.init());

    adc.setChannelVoltageMv(36, 1650.0f);  // R == 3300 Ohm
    reed.poll(clock.millis());

    const SensorMeasurement& m = reed.getLastMeasurement();
    TEST_ASSERT_FALSE(m.measurementValid);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorHealthState::CALIBRATION_REQUIRED),
                            static_cast<uint8_t>(m.health));
    TEST_ASSERT_TRUE(m.rawVoltageMv.hasValue());
    TEST_ASSERT_TRUE(m.resistanceOhms.hasValue());
    TEST_ASSERT_FLOAT_WITHIN(5.0f, 3300.0f, m.resistanceOhms.value);
    TEST_ASSERT_FALSE(m.waterLevelPct.hasValue());
}

void test_reed_increasing_and_decreasing_resistance_and_hysteresis() {
    MockAdc adc;
    MockClock clock;
    tank::TankModel tankModel(tank::TankConfiguration::createVerticalCylinder(2.0f, 2000.0f));
    ResistiveReedSensor reed(2U, adc, clock);
    reed.setTankModel(&tankModel);

    // Decreasing resistance configuration (higher water level -> lower resistance/voltage)
    ResistiveReedConfig cfg  = ResistiveReedConfig::createDefaultDisabled();
    cfg.enabled              = true;
    cfg.adcPin               = 36;
    cfg.sampleIntervalMs     = 100U;
    cfg.medianWindow         = 3U;
    cfg.averageWindow        = 1U;
    cfg.hysteresisMv         = 40.0f;
    cfg.stepDebounceSamples  = 2U;
    cfg.calibration          = TankSensorSimulator::makeStandard5StepReedTable(false);

    TEST_ASSERT_TRUE(reed.configure(cfg));
    TEST_ASSERT_TRUE(reed.init());

    // Step 2 (50% level, R = 2700 Ohm -> ~1485 mV)
    const float vStep2 = cfg.calibration.steps[2].expectedVoltageMv;
    for (int i = 0; i < 3; ++i) {
        adc.setChannelVoltageMv(36, vStep2);
        clock.advanceMs(100U);
        reed.poll(clock.millis());
    }
    TEST_ASSERT_TRUE(reed.getLastMeasurement().measurementValid);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(MeasurementCategory::DISCRETE),
                            static_cast<uint8_t>(reed.getLastMeasurement().category));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 50.0f, reed.getLastMeasurement().waterLevelPct.value);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 37.5f, reed.getLastMeasurement().minPossibleLevelPct.value);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 62.5f, reed.getLastMeasurement().maxPossibleLevelPct.value);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 1000.0f, reed.getLastMeasurement().waterVolumeLiters.value);

    // Slight drift just outside step 2's core window but inside hysteresis band keeps step 2
    adc.setChannelVoltageMv(36, cfg.calibration.steps[2].maxVoltageMv + 20.0f);
    for (int i = 0; i < 3; ++i) {
        clock.advanceMs(100U);
        reed.poll(clock.millis());
    }
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 50.0f, reed.getLastMeasurement().waterLevelPct.value);

    // Move clearly into step 4 (100% level, lowest resistance in decreasing table)
    const float vStep4 = cfg.calibration.steps[4].expectedVoltageMv;
    adc.setChannelVoltageMv(36, vStep4);
    for (int i = 0; i < 5; ++i) {
        clock.advanceMs(100U);
        reed.poll(clock.millis());
    }
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 100.0f, reed.getLastMeasurement().waterLevelPct.value);
}

void test_reed_endpoint_handling_and_adc_saturation_faults() {
    MockAdc adc;
    MockClock clock;
    ResistiveReedSensor reed(2U, adc, clock);

    // Table whose valid step 0 overlaps 0 V -> short circuit is NOT distinguishable from empty!
    ResistiveReedConfig cfg = ResistiveReedConfig::createDefaultDisabled();
    cfg.enabled             = true;
    cfg.adcPin              = 36;
    cfg.sampleIntervalMs    = 100U;
    cfg.medianWindow        = 1U;
    cfg.averageWindow       = 1U;
    cfg.calibration         = TankSensorSimulator::makeStandard5StepReedTable(true);
    cfg.calibration.steps[0].nominalResistanceOhms = 0.0f;
    cfg.calibration.steps[0].expectedVoltageMv     = 10.0f;
    cfg.calibration.steps[0].minVoltageMv          = 0.0f;
    cfg.calibration.steps[0].maxVoltageMv          = 120.0f;

    TEST_ASSERT_FALSE(cfg.calibration.isShortCircuitDistinguishable());
    TEST_ASSERT_TRUE(cfg.calibration.isOpenCircuitDistinguishable());

    TEST_ASSERT_TRUE(reed.configure(cfg));
    TEST_ASSERT_TRUE(reed.init());

    // 0 V must report valid empty tank (0%), NOT a SHORT_CIRCUIT fault!
    adc.setChannel(36, 0, 0.0f);
    clock.advanceMs(100U);
    reed.poll(clock.millis());
    TEST_ASSERT_TRUE(reed.getLastMeasurement().measurementValid);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, reed.getLastMeasurement().waterLevelPct.value);

    // High saturation (open circuit) IS distinguishable -> immediately excluded & faulted
    adc.setChannel(36, 4095, 3290.0f);
    clock.advanceMs(100U);
    reed.poll(clock.millis());
    TEST_ASSERT_FALSE(reed.getLastMeasurement().measurementValid);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorFaultCode::OPEN_CIRCUIT),
                            static_cast<uint8_t>(reed.getLastMeasurement().faultCode));
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_reed_uncalibrated_reports_raw_and_calibration_required);
    RUN_TEST(test_reed_increasing_and_decreasing_resistance_and_hysteresis);
    RUN_TEST(test_reed_endpoint_handling_and_adc_saturation_faults);
    return UNITY_END();
}
