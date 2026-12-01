#include <unity.h>

#include "PressureCalibration.h"
#include "ReedCalibration.h"
#include "mock/SensorSimulation.h"

using namespace tankview;
using namespace tankview::calibration;
using namespace tankview::sensors::sim;

void setUp() {}
void tearDown() {}

void test_reed_divider_resistance_calculation_and_div_zero_guard() {
    // R = 3300 Ohm with Rpullup = 3300 Ohm at 3300 mV -> Vadc = 1650 mV
    const float v = ReedCalibrationTable::expectedVoltageFromResistance(3300.0f, 3300.0f, 3300.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 1650.0f, v);

    const OptionalFloat r = ReedCalibrationTable::resistanceFromVoltage(3300.0f, 3300.0f, 1650.0f);
    TEST_ASSERT_TRUE(r.hasValue());
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 3300.0f, r.value);

    // Division-by-zero / saturation near Vcc must return none safely
    TEST_ASSERT_FALSE(ReedCalibrationTable::resistanceFromVoltage(3300.0f, 3300.0f, 3300.0f).hasValue());
    TEST_ASSERT_FALSE(ReedCalibrationTable::resistanceFromVoltage(3300.0f, 3300.0f, 3295.0f).hasValue());
    TEST_ASSERT_FALSE(ReedCalibrationTable::resistanceFromVoltage(3300.0f, 3300.0f, -10.0f).hasValue());
}

void test_reed_table_validation_increasing_and_decreasing_and_errors() {
    ReedCalibrationTable asc = TankSensorSimulator::makeStandard5StepReedTable(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ReedCalibrationError::NONE),
                            static_cast<uint8_t>(asc.validate()));
    TEST_ASSERT_TRUE(asc.isResistanceIncreasingWithLevel());

    ReedCalibrationTable desc = TankSensorSimulator::makeStandard5StepReedTable(false);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ReedCalibrationError::NONE),
                            static_cast<uint8_t>(desc.validate()));
    TEST_ASSERT_FALSE(desc.isResistanceIncreasingWithLevel());

    // Overlapping ranges rejected
    ReedCalibrationTable overlap = asc;
    overlap.steps[1].minVoltageMv = overlap.steps[0].maxVoltageMv - 10.0f;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ReedCalibrationError::OVERLAPPING_RANGES),
                            static_cast<uint8_t>(overlap.validate()));

    // Inconsistent ordering rejected
    ReedCalibrationTable badOrder = asc;
    badOrder.steps[2].levelPercent = 90.0f;
    badOrder.steps[2].minLevelPercent = 85.0f;
    badOrder.steps[2].maxLevelPercent = 95.0f;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ReedCalibrationError::INCONSISTENT_ORDERING),
                            static_cast<uint8_t>(badOrder.validate()));

    // Unreachable voltage (> Vcc) rejected
    ReedCalibrationTable unreachable = asc;
    unreachable.steps[4].maxVoltageMv = 3500.0f;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ReedCalibrationError::UNREACHABLE_VOLTAGE),
                            static_cast<uint8_t>(unreachable.validate()));
}

void test_pressure_two_point_calibration_and_hydrostatic_depth() {
    // 0 Pa -> 100000 raw, 20000 Pa -> 1100000 raw
    PressureCalibrationData cal = PressureCalibrationData::createTwoPoint(
        100000, 1100000, 20000.0f, 1000U, false);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PressureCalibrationError::NONE),
                            static_cast<uint8_t>(cal.validate()));

    const OptionalFloat pa = cal.rawToPressurePa(590332.5f);  // ~9806.65 Pa
    TEST_ASSERT_TRUE(pa.hasValue());
    TEST_ASSERT_FLOAT_WITHIN(5.0f, 9806.65f, pa.value);

    // h = 9806.65 / (1000 * 9.80665) = 1.000 m
    const OptionalFloat h = cal.pressureToDepthMeters(9806.65f);
    TEST_ASSERT_TRUE(h.hasValue());
    TEST_ASSERT_FLOAT_WITHIN(0.002f, 1.0f, h.value);

    // Out-of-range pressure (> 40 kPa) must NOT be silently clamped into valid depth
    TEST_ASSERT_FALSE(cal.pressureToDepthMeters(45000.0f).hasValue());
    TEST_ASSERT_FALSE(cal.pressureToDepthMeters(-500.0f).hasValue());
}

void test_pressure_invalid_calibration_and_direct_depth_table() {
    // Zero-span rejected
    PressureCalibrationData zeroSpan =
        PressureCalibrationData::createTwoPoint(50000, 50000, 10000.0f, 100U, false);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PressureCalibrationError::ZERO_SPAN),
                            static_cast<uint8_t>(zeroSpan.validate()));

    // Mismatched direction rejected
    PressureCalibrationData wrongDir =
        PressureCalibrationData::createTwoPoint(500000, 100000, 10000.0f, 100U, false);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PressureCalibrationError::INVALID_DIRECTION),
                            static_cast<uint8_t>(wrongDir.validate()));

    // Inverted direction accepted when explicitly flagged
    PressureCalibrationData invCal =
        PressureCalibrationData::createTwoPoint(500000, 100000, 10000.0f, 100U, true);
    TEST_ASSERT_TRUE(invCal.isValid());
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 5000.0f, invCal.rawToPressurePa(300000.0f).value);

    // Direct trapped-air installation depth table overrides linear hydrostatic formula
    invCal.useDepthTable   = true;
    invCal.depthPointCount = 3U;
    invCal.depthPoints[0]  = {0.0f, 0.0f};
    invCal.depthPoints[1]  = {8000.0f, 1.0f};   // Non-linear trapped-air tube calibration
    invCal.depthPoints[2]  = {18000.0f, 2.0f};
    TEST_ASSERT_TRUE(invCal.isValid());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, invCal.pressureToDepthMeters(8000.0f).value);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.5f, invCal.pressureToDepthMeters(13000.0f).value);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_reed_divider_resistance_calculation_and_div_zero_guard);
    RUN_TEST(test_reed_table_validation_increasing_and_decreasing_and_errors);
    RUN_TEST(test_pressure_two_point_calibration_and_hydrostatic_depth);
    RUN_TEST(test_pressure_invalid_calibration_and_direct_depth_table);
    return UNITY_END();
}
