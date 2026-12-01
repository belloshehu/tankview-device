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

void test_supported_options_and_duplicate_or_unsupported_rejection() {
    size_t count = 0U;
    const SensorOptionInfo* opts = SensorConfigurationService::getSupportedSensorOptions(count);
    TEST_ASSERT_EQUAL_UINT32(4U, static_cast<uint32_t>(count));
    TEST_ASSERT_EQUAL_STRING("Float switch", opts[0].displayName);
    TEST_ASSERT_EQUAL_STRING("Reed switch", opts[1].displayName);
    TEST_ASSERT_EQUAL_STRING("Pressure sensor", opts[2].displayName);
    TEST_ASSERT_EQUAL_STRING("No sensor", opts[3].displayName);

    MockClock clock;
    MockGpio gpio;
    MockAdc adc;
    MockHx710Bus hx710;
    MockRelay relay(true, false);
    MockConfigurationStorage storage;
    SimulationSafetyAuthorizer safety(true);

    PressureHx710Sensor pDrv(1U, hx710, clock);
    ResistiveReedSensor rDrv(2U, adc, clock);
    FloatSwitchSensor fDrv(3U, gpio, clock);
    SensorManager sm(clock);
    sm.attachSensors(&pDrv, &rDrv, &fDrv);
    PumpController pump(relay, clock, sm, safety, false);
    SensorConfigurationService svc(sm, pump, storage);
    svc.loadOrApplyFactoryDefaults();

    // Unsupported future sensor rejected
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ConfigServiceResult::INVALID_SENSOR_TYPE),
                            static_cast<uint8_t>(svc.setPrimarySensor(SensorType::ULTRASONIC)));

    // Duplicate primary == secondary rejected
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ConfigServiceResult::DUPLICATE_SENSOR),
                            static_cast<uint8_t>(svc.setSecondarySensor(SensorType::FLOAT_SWITCH)));
}

void test_safe_sensor_switching_while_pumping_stops_pump_and_handles_failures() {
    MockClock clock;
    MockGpio gpio;
    MockAdc adc;
    MockHx710Bus hx710;
    MockRelay relay(true, false);
    MockConfigurationStorage storage;
    SimulationSafetyAuthorizer safety(true);

    TankSensorSimulator sim(clock, gpio, adc, hx710);
    sim.setLevelPercent(20.0f);  // Below float stop -> cable float demands fill
    sim.applyToHardwareMocks(0U);

    PressureHx710Sensor pDrv(1U, hx710, clock, MeasurementSource::MEASURED);
    ResistiveReedSensor rDrv(2U, adc, clock, MeasurementSource::MEASURED);
    FloatSwitchSensor fDrv(3U, gpio, clock, MeasurementSource::MEASURED);
    SensorManager sm(clock);
    sm.attachSensors(&pDrv, &rDrv, &fDrv);
    PumpController pump(relay, clock, sm, safety, false);
    SensorConfigurationService svc(sm, pump, storage);

    svc.loadOrApplyFactoryDefaults();
    svc.setInstallationVerified(true);
    clock.advanceMs(70000UL);  // Clear boot cooldown
    sm.poll();

    // Start manual pump cleanly on float switch
    pump.submitCommand(PumpCommand::makeSetMode(1U, PumpCommandSource::PHYSICAL_BUTTON, clock.millis(), PumpMode::MANUAL, true));
    const PumpCommandResult startRes = pump.submitCommand(
        PumpCommand::makeStart(2U, PumpCommandSource::PHYSICAL_BUTTON, clock.millis(), 300UL, true));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpCommandResultCode::ACCEPTED),
                            static_cast<uint8_t>(startRes.code));
    TEST_ASSERT_TRUE(pump.isRelayCommandedOn());

    // Switch primary sensor while pump is RUNNING -> pump MUST stop immediately and stay OFF!
    const ConfigServiceResult swRes = svc.setPrimarySensor(SensorType::PRESSURE_HX710);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ConfigServiceResult::OK),
                            static_cast<uint8_t>(swRes));
    TEST_ASSERT_FALSE(pump.isRelayCommandedOn());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpStopReason::SENSOR_CONFIGURATION_CHANGED),
                            static_cast<uint8_t>(pump.getLastStopReason()));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorType::PRESSURE_HX710),
                            static_cast<uint8_t>(svc.getPrimarySensor()));

    // Persistence failure rolls back cleanly and keeps pump OFF
    storage.setFailWrites(true);
    const ConfigServiceResult failPersist = svc.setPrimarySensor(SensorType::RESISTIVE_REED);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ConfigServiceResult::PERSISTENCE_FAILED),
                            static_cast<uint8_t>(failPersist));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorType::PRESSURE_HX710),
                            static_cast<uint8_t>(svc.getPrimarySensor()));
    TEST_ASSERT_FALSE(pump.isRelayCommandedOn());
    storage.setFailWrites(false);

    // Sensor init failure rolls back safely
    hx710.setFailInit(true);
    svc.setPrimarySensor(SensorType::FLOAT_SWITCH);
    const ConfigServiceResult failInit = svc.setPrimarySensor(SensorType::PRESSURE_HX710);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ConfigServiceResult::SENSOR_INIT_FAILED),
                            static_cast<uint8_t>(failInit));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorType::FLOAT_SWITCH),
                            static_cast<uint8_t>(svc.getPrimarySensor()));

    // Factory reset restores FLOAT_SWITCH default & unverified state
    hx710.setFailInit(false);
    svc.setPrimarySensor(SensorType::PRESSURE_HX710);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ConfigServiceResult::OK),
                            static_cast<uint8_t>(svc.factoryReset()));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorType::FLOAT_SWITCH),
                            static_cast<uint8_t>(svc.getPrimarySensor()));
    TEST_ASSERT_FALSE(svc.isInstallationVerified());
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_supported_options_and_duplicate_or_unsupported_rejection);
    RUN_TEST(test_safe_sensor_switching_while_pumping_stops_pump_and_handles_failures);
    return UNITY_END();
}
