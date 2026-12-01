#include <unity.h>

#include "SensorHealth.h"

using namespace tankview::sensors;

void setUp() {}
void tearDown() {}

void test_health_delayed_fault_confirmation_and_recovery_hysteresis() {
    SensorHealthTracker tracker;
    tracker.configure({3U, 3U, 2000UL, 2U});
    tracker.setCalibrationStatus(CalibrationStatus::CALIBRATED);

    tracker.recordSuccess(100U, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorHealthState::HEALTHY),
                            static_cast<uint8_t>(tracker.getState()));
    TEST_ASSERT_TRUE(tracker.isTrusted());

    // Single transient failure -> DEGRADED, not immediately FAULTY
    tracker.recordFailure(200U, SensorFaultCode::OUT_OF_RANGE, false, false);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorHealthState::DEGRADED),
                            static_cast<uint8_t>(tracker.getState()));
    TEST_ASSERT_FALSE(tracker.getMetrics().faultConfirmed);

    // 2nd and 3rd consecutive failures confirm FAULTY
    tracker.recordFailure(300U, SensorFaultCode::OUT_OF_RANGE, false, false);
    tracker.recordFailure(400U, SensorFaultCode::OUT_OF_RANGE, false, false);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorHealthState::FAULTY),
                            static_cast<uint8_t>(tracker.getState()));
    TEST_ASSERT_TRUE(tracker.getMetrics().faultConfirmed);
    TEST_ASSERT_FALSE(tracker.isTrusted());

    // Recovery requires 3 consecutive valid readings
    tracker.recordSuccess(500U, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorHealthState::FAULTY),
                            static_cast<uint8_t>(tracker.getState()));
    tracker.recordSuccess(600U, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorHealthState::FAULTY),
                            static_cast<uint8_t>(tracker.getState()));
    tracker.recordSuccess(700U, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorHealthState::HEALTHY),
                            static_cast<uint8_t>(tracker.getState()));
    TEST_ASSERT_EQUAL_UINT32(1U, tracker.getMetrics().recoveryCount);
}

void test_health_staleness_and_calibration_required() {
    SensorHealthTracker tracker;
    tracker.configure({3U, 2U, 1000UL, 2U});
    tracker.setCalibrationStatus(CalibrationStatus::UNCALIBRATED);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorHealthState::CALIBRATION_REQUIRED),
                            static_cast<uint8_t>(tracker.getState()));
    TEST_ASSERT_FALSE(tracker.isTrusted());

    tracker.setCalibrationStatus(CalibrationStatus::CALIBRATED);
    tracker.recordSuccess(1000U, true);
    TEST_ASSERT_FALSE(tracker.evaluateFreshness(1500U));
    TEST_ASSERT_TRUE(tracker.evaluateFreshness(2500U));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorHealthState::STALE),
                            static_cast<uint8_t>(tracker.getState()));
    TEST_ASSERT_FALSE(tracker.isTrusted());
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_health_delayed_fault_confirmation_and_recovery_hysteresis);
    RUN_TEST(test_health_staleness_and_calibration_required);
    return UNITY_END();
}
