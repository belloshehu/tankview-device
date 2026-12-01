#include <unity.h>

#include "FloatSwitch/FloatSwitchSensor.h"
#include "MockBoardHal.h"

using namespace tankview;
using namespace tankview::hal;
using namespace tankview::sensors;

void setUp() {}
void tearDown() {}

void test_float_switch_polarity_and_binary_threshold_bounds() {
    MockGpio gpio;
    MockClock clock;
    FloatSwitchSensor fs(3U, gpio, clock);

    FloatSwitchConfig cfg = FloatSwitchConfig::createDefaultDisabled();
    cfg.enabled           = true;
    cfg.pin               = 39;
    cfg.normallyOpen      = true;
    cfg.activeHigh        = false;  // Active LOW (external pull-up)
    cfg.debounceMs        = 50U;
    cfg.thresholdLevelPct = 90.0f;
    cfg.detectsAtOrAbove  = true;

    // Inactive initially (HIGH)
    gpio.setInputLevel(39, true);
    TEST_ASSERT_TRUE(fs.configure(cfg));
    TEST_ASSERT_TRUE(fs.init());

    // GPIO39 must be configured as floating input (relies on external pull resistor)
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PinMode::GPIO_INPUT_FLOATING),
                            static_cast<uint8_t>(gpio.getMode(39)));

    const SensorMeasurement& mLow = fs.getLastMeasurement();
    TEST_ASSERT_TRUE(mLow.measurementValid);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(MeasurementCategory::BINARY_THRESHOLD),
                            static_cast<uint8_t>(mLow.category));
    // Must NOT fabricate a continuous water-level percentage (no 0% or 100%!)
    TEST_ASSERT_FALSE(mLow.waterLevelPct.hasValue());
    TEST_ASSERT_TRUE(mLow.thresholdReached.hasValue());
    TEST_ASSERT_FALSE(mLow.thresholdReached.value);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, mLow.minPossibleLevelPct.value);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 90.0f, mLow.maxPossibleLevelPct.value);

    // Transition to active (LOW) — must debounce (50 ms) before reporting active
    gpio.setInputLevel(39, false);
    fs.poll(clock.millis());  // t = 0 ms: first edge observed
    clock.advanceMs(20U);
    fs.poll(clock.millis());  // t = 20 ms (< 50 ms debounce)
    TEST_ASSERT_FALSE(fs.getLastMeasurement().thresholdReached.value);
    TEST_ASSERT_FALSE(fs.hasCrossedThreshold());

    clock.advanceMs(40U);  // t = 60 ms (>= 50 ms debounce)
    fs.poll(clock.millis());
    TEST_ASSERT_TRUE(fs.hasCrossedThreshold());
    const SensorMeasurement& mHigh = fs.getLastMeasurement();
    TEST_ASSERT_TRUE(mHigh.thresholdReached.value);
    TEST_ASSERT_FALSE(mHigh.waterLevelPct.hasValue());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 90.0f, mHigh.minPossibleLevelPct.value);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, mHigh.maxPossibleLevelPct.value);
}

void test_float_switch_nc_active_high_and_chattering_fault() {
    MockGpio gpio;
    MockClock clock;
    FloatSwitchSensor fs(3U, gpio, clock);

    FloatSwitchConfig cfg     = FloatSwitchConfig::createDefaultDisabled();
    cfg.enabled               = true;
    cfg.pin                   = 39;
    cfg.normallyOpen          = false;  // Normally Closed
    cfg.activeHigh            = true;   // Closed = HIGH; opens (LOW) when actuated
    cfg.debounceMs            = 40U;
    cfg.thresholdLevelPct     = 20.0f;
    cfg.detectsAtOrAbove      = false;  // Low-level switch: active means <= 20%
    cfg.chatterMaxTransitions = 4U;
    cfg.chatterWindowMs       = 1000U;

    gpio.setInputLevel(39, false);  // Opened -> active -> level <= 20%
    TEST_ASSERT_TRUE(fs.configure(cfg));
    TEST_ASSERT_TRUE(fs.init());
    TEST_ASSERT_TRUE(fs.getLastMeasurement().thresholdReached.value);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, fs.getLastMeasurement().minPossibleLevelPct.value);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 20.0f, fs.getLastMeasurement().maxPossibleLevelPct.value);

    // Rapid chattering triggers EXCESSIVE_SWITCHING and invalidates measurement immediately
    for (int i = 0; i < 6; ++i) {
        gpio.setInputLevel(39, (i % 2) == 0);
        clock.advanceMs(15U);
        fs.poll(clock.millis());
    }
    TEST_ASSERT_FALSE(fs.getLastMeasurement().measurementValid);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorFaultCode::EXCESSIVE_SWITCHING),
                            static_cast<uint8_t>(fs.getLastMeasurement().faultCode));
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_float_switch_polarity_and_binary_threshold_bounds);
    RUN_TEST(test_float_switch_nc_active_high_and_chattering_fault);
    return UNITY_END();
}
