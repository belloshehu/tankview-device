#include <unity.h>

#include "MockBoardHal.h"
#include "PressureHX710/PressureHx710Sensor.h"
#include "TankModel.h"
#include "mock/SensorSimulation.h"

using namespace tankview;
using namespace tankview::hal;
using namespace tankview::sensors;
using namespace tankview::sensors::sim;

void setUp() {}
void tearDown() {}

void test_pressure_uncalibrated_exposes_raw_and_nonblocking_ready() {
    MockHx710Bus bus;
    MockClock clock;
    PressureHx710Sensor sensor(1U, bus, clock);

    PressureHx710Config cfg = PressureHx710Config::createDefaultDisabled();
    cfg.enabled             = true;
    cfg.doutPin             = 34;
    cfg.sckPin              = 23;
    cfg.hx710bMode          = Hx710bMode::DIFF_10HZ;
    cfg.sampleIntervalMs    = 100U;
    cfg.dataReadyTimeoutMs  = 500U;

    TEST_ASSERT_TRUE(sensor.configure(cfg));
    TEST_ASSERT_TRUE(sensor.init());

    // When DOUT not ready and below timeout, poll() returns immediately (non-blocking)
    bus.setDataReady(false);
    clock.advanceMs(100U);
    TEST_ASSERT_FALSE(sensor.poll(clock.millis()));
    TEST_ASSERT_EQUAL_UINT32(0U, bus.getReadCount());

    // When ready, raw 24-bit ADC is exposed with CALIBRATION_REQUIRED
    bus.setDataReady(true);
    bus.setRawValue(321000);
    clock.advanceMs(100U);
    TEST_ASSERT_TRUE(sensor.poll(clock.millis()));
    TEST_ASSERT_FALSE(sensor.getLastMeasurement().measurementValid);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorHealthState::CALIBRATION_REQUIRED),
                            static_cast<uint8_t>(sensor.getLastMeasurement().health));
    TEST_ASSERT_EQUAL_INT32(321000, sensor.getLastMeasurement().rawAdc.value);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(Hx710bMode::DIFF_10HZ),
                            static_cast<uint8_t>(bus.getLastMode()));
}

void test_pressure_calibrated_measurement_and_stable_level_not_faulted() {
    MockHx710Bus bus;
    MockClock clock;
    tank::TankModel tankModel(tank::TankConfiguration::createVerticalCylinder(2.0f, 2000.0f));
    PressureHx710Sensor sensor(1U, bus, clock);
    sensor.setTankModel(&tankModel);

    PressureHx710Config cfg = PressureHx710Config::createDefaultDisabled();
    cfg.enabled             = true;
    cfg.sampleIntervalMs    = 100U;
    cfg.medianWindow        = 3U;
    cfg.ewmaAlpha           = 0.5f;
    cfg.calibration         = TankSensorSimulator::makeStandardPressureCal(100000, 1100000, 20000.0f);

    TEST_ASSERT_TRUE(sensor.configure(cfg));
    TEST_ASSERT_TRUE(sensor.init());

    // Constant 1.0 m water depth (~9806.65 Pa -> raw ~590333) across 20 polls must stay HEALTHY!
    bus.setDataReady(true);
    bus.setRawValue(590333);
    for (int i = 0; i < 20; ++i) {
        clock.advanceMs(100U);
        sensor.poll(clock.millis());
    }

    const SensorMeasurement& m = sensor.getLastMeasurement();
    TEST_ASSERT_TRUE(m.measurementValid);
    TEST_ASSERT_TRUE(m.isStable);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorHealthState::HEALTHY),
                            static_cast<uint8_t>(m.health));
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 1.0f, m.waterDepthMeters.value);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 50.0f, m.waterLevelPct.value);
    TEST_ASSERT_FLOAT_WITHIN(20.0f, 1000.0f, m.waterVolumeLiters.value);
}

void test_pressure_timeout_saturation_and_out_of_range() {
    MockHx710Bus bus;
    MockClock clock;
    tank::TankModel tankModel(tank::TankConfiguration::createVerticalCylinder(2.0f, 2000.0f));
    PressureHx710Sensor sensor(1U, bus, clock);
    sensor.setTankModel(&tankModel);

    PressureHx710Config cfg = PressureHx710Config::createDefaultDisabled();
    cfg.enabled             = true;
    cfg.sampleIntervalMs    = 100U;
    cfg.dataReadyTimeoutMs  = 300U;
    cfg.medianWindow        = 1U;
    cfg.calibration         = TankSensorSimulator::makeStandardPressureCal(100000, 1100000, 20000.0f);

    TEST_ASSERT_TRUE(sensor.configure(cfg));
    TEST_ASSERT_TRUE(sensor.init());

    // 1. Data-ready timeout
    bus.setDataReady(false);
    clock.advanceMs(400U);
    TEST_ASSERT_TRUE(sensor.poll(clock.millis()));
    TEST_ASSERT_FALSE(sensor.getLastMeasurement().measurementValid);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorFaultCode::DATA_READY_TIMEOUT),
                            static_cast<uint8_t>(sensor.getLastMeasurement().faultCode));

    // 2. 24-bit ADC saturation
    bus.setDataReady(true);
    bus.setRawValue(8388607);
    clock.advanceMs(100U);
    TEST_ASSERT_TRUE(sensor.poll(clock.millis()));
    TEST_ASSERT_FALSE(sensor.getLastMeasurement().measurementValid);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorFaultCode::ADC_SATURATED_HIGH),
                            static_cast<uint8_t>(sensor.getLastMeasurement().faultCode));

    // 3. Out-of-range pressure (> 40 kPa -> raw 2,350,000 -> 45 kPa) must NOT clamp into valid %
    bus.setRawValue(2350000);
    clock.advanceMs(100U);
    TEST_ASSERT_TRUE(sensor.poll(clock.millis()));
    TEST_ASSERT_FALSE(sensor.getLastMeasurement().measurementValid);
    TEST_ASSERT_FALSE(sensor.getLastMeasurement().waterLevelPct.hasValue());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorFaultCode::OUT_OF_RANGE),
                            static_cast<uint8_t>(sensor.getLastMeasurement().faultCode));
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_pressure_uncalibrated_exposes_raw_and_nonblocking_ready);
    RUN_TEST(test_pressure_calibrated_measurement_and_stable_level_not_faulted);
    RUN_TEST(test_pressure_timeout_saturation_and_out_of_range);
    return UNITY_END();
}
