#include <unity.h>

#include "FloatSwitch/FloatSwitchSensor.h"
#include "MockBoardHal.h"
#include "PressureHX710/PressureHx710Sensor.h"
#include "PumpController.h"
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

void test_modes_predictive_not_ready_expired_and_duplicate_commands() {
    MockClock clock;
    MockGpio gpio;
    MockAdc adc;
    MockHx710Bus hx710;
    MockRelay relay(true, false);
    SimulationSafetyAuthorizer safety(true);

    TankSensorSimulator sim(clock, gpio, adc, hx710);
    sim.setLevelPercent(20.0f);
    sim.applyToHardwareMocks(0U);

    FloatSwitchSensor fDrv(3U, gpio, clock, MeasurementSource::MEASURED);
    SensorManager sm(clock);
    sm.attachSensors(nullptr, nullptr, &fDrv);
    sm.configure(SensorSystemConfiguration::createFactoryDefault());
    sm.init();

    PumpController pump(relay, clock, sm, safety, false);
    pump.setInstallationVerified(true);
    PumpConfiguration pcfg = PumpConfiguration::createSafeDefault();
    pcfg.minRestartIntervalSec = 10UL;
    TEST_ASSERT_TRUE(pump.init(pcfg, PumpMode::OFF, 1U));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpState::STATE_DISABLED),
                            static_cast<uint8_t>(pump.getState()));

    // Predictive mode MUST return NOT_READY in Phase 4
    const PumpCommandResult predRes = pump.submitCommand(
        PumpCommand::makeSetMode(1U, PumpCommandSource::PHYSICAL_BUTTON, clock.millis(), PumpMode::PREDICTIVE));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpCommandResultCode::NOT_READY),
                            static_cast<uint8_t>(predRes.code));

    // Switch to MANUAL, advance past cooldown
    pump.submitCommand(PumpCommand::makeSetMode(2U, PumpCommandSource::PHYSICAL_BUTTON, clock.millis(), PumpMode::MANUAL));
    clock.advanceMs(15000UL);
    sm.poll();

    // Expired command rejected
    PumpCommand expired = PumpCommand::makeStart(10U, PumpCommandSource::LOCAL_WEB, clock.millis(), 60UL, true);
    expired.expiresAtMs = clock.millis() - 100U;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpCommandResultCode::EXPIRED_COMMAND),
                            static_cast<uint8_t>(pump.submitCommand(expired).code));

    // Manual start requires bounded duration
    PumpCommand zeroDur = PumpCommand::makeStart(11U, PumpCommandSource::LOCAL_WEB, clock.millis(), 0UL, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpCommandResultCode::RUNTIME_LIMIT_EXCEEDED),
                            static_cast<uint8_t>(pump.submitCommand(zeroDur).code));

    // Valid start accepted; duplicate commandId rejected after stop
    PumpCommand okStart = PumpCommand::makeStart(12U, PumpCommandSource::LOCAL_WEB, clock.millis(), 60UL, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpCommandResultCode::ACCEPTED),
                            static_cast<uint8_t>(pump.submitCommand(okStart).code));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpState::RUNNING),
                            static_cast<uint8_t>(pump.getState()));

    pump.submitCommand(PumpCommand::makeStop(13U, PumpCommandSource::LOCAL_WEB, clock.millis()));
    clock.advanceMs(15000UL);
    sm.poll();
    pump.tick();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpCommandResultCode::DUPLICATE_COMMAND),
                            static_cast<uint8_t>(pump.submitCommand(okStart).code));
}

void test_runtime_limit_cooldown_rollover_emergency_stop_lockout_and_session() {
    MockClock clock;
    // Start near uint32_t rollover to verify monotonic timer rollover safety!
    clock.setMillis(0xFFFFE000UL);

    MockGpio gpio;
    MockAdc adc;
    MockHx710Bus hx710;
    MockRelay relay(true, false);
    SimulationSafetyAuthorizer safety(true);

    TankSensorSimulator sim(clock, gpio, adc, hx710);
    sim.setLevelPercent(30.0f);
    sim.applyToHardwareMocks(0U);

    PressureHx710Sensor pDrv(1U, hx710, clock, MeasurementSource::MEASURED);
    SensorManager sm(clock);
    sm.attachSensors(&pDrv, nullptr, nullptr);

    SensorSystemConfiguration sc       = SensorSystemConfiguration::createUnconfigured();
    sc.primaryType                     = SensorType::PRESSURE_HX710;
    sc.tankConfig                      = tank::TankConfiguration::createVerticalCylinder(2.0f, 2000.0f);
    sc.pressureConfig.enabled          = true;
    sc.pressureConfig.sampleIntervalMs = 100U;
    sc.pressureConfig.medianWindow     = 1U;
    sc.pressureConfig.calibration      = TankSensorSimulator::makeStandardPressureCal();
    sm.configure(sc);
    sm.init();

    PumpController pump(relay, clock, sm, safety, false);
    pump.setInstallationVerified(true);
    PumpConfiguration pcfg       = PumpConfiguration::createSafeDefault();
    pcfg.maxContinuousRuntimeSec = 10UL;
    pcfg.maxManualRuntimeSec     = 10UL;
    pcfg.minRestartIntervalSec   = 5UL;
    pcfg.maxStartsPerHour        = 2U;
    TEST_ASSERT_TRUE(pump.init(pcfg, PumpMode::MANUAL, 1U));

    // Advance past rollover (uint32 wraparound) and clear cooldown
    clock.advanceMs(12000UL);
    sm.poll();
    pump.tick();

    // Start manual pump for 10 s across monotonic timeline
    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(PumpCommandResultCode::ACCEPTED),
        static_cast<uint8_t>(pump.submitCommand(
            PumpCommand::makeStart(20U, PumpCommandSource::PHYSICAL_BUTTON, clock.millis(), 10UL, true)).code));

    // Run 11 s -> MUST enforce MAXIMUM_RUNTIME_REACHED and enter COOLDOWN
    for (int s = 0; s < 11; ++s) {
        clock.advanceMs(1000UL);
        sm.poll();
        pump.tick();
    }
    TEST_ASSERT_FALSE(pump.isRelayCommandedOn());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpState::COOLDOWN),
                            static_cast<uint8_t>(pump.getState()));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpStopReason::MAXIMUM_RUNTIME_REACHED),
                            static_cast<uint8_t>(pump.getLastStopReason()));

    // Verify completed session record was captured
    TEST_ASSERT_EQUAL_UINT32(1U, static_cast<uint32_t>(pump.getSessionHistory().count()));
    const PumpSessionRecord* rec = pump.getSessionHistory().latest(0U);
    TEST_ASSERT_NOT_NULL(rec);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpStopReason::MAXIMUM_RUNTIME_REACHED),
                            static_cast<uint8_t>(rec->stopReason));
    TEST_ASSERT_TRUE(rec->faultEncountered);
    TEST_ASSERT_FALSE(rec->learningEligible);

    // Restart during cooldown rejected
    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(PumpCommandResultCode::RESTART_DELAY_ACTIVE),
        static_cast<uint8_t>(pump.submitCommand(
            PumpCommand::makeStart(21U, PumpCommandSource::PHYSICAL_BUTTON, clock.millis(), 5UL, true)).code));

    // Wait cooldown, start again, then trigger Emergency Stop -> immediate FAULT_LOCKOUT
    clock.advanceMs(6000UL);
    sm.poll();
    pump.tick();
    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(PumpCommandResultCode::ACCEPTED),
        static_cast<uint8_t>(pump.submitCommand(
            PumpCommand::makeStart(22U, PumpCommandSource::PHYSICAL_BUTTON, clock.millis(), 5UL, true)).code));

    pump.emergencyStop(PumpCommandSource::SAFETY_MANAGER, "test_estop");
    TEST_ASSERT_FALSE(pump.isRelayCommandedOn());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpState::FAULT_LOCKOUT),
                            static_cast<uint8_t>(pump.getState()));

    // Unauthorized reset rejected; authorized reset clears lockout WITHOUT starting pump!
    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(PumpCommandResultCode::UNAUTHORIZED),
        static_cast<uint8_t>(pump.submitCommand(
            PumpCommand::makeResetFault(23U, PumpCommandSource::PHYSICAL_BUTTON, clock.millis(), false)).code));
    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(PumpCommandResultCode::ACCEPTED),
        static_cast<uint8_t>(pump.submitCommand(
            PumpCommand::makeResetFault(24U, PumpCommandSource::PHYSICAL_BUTTON, clock.millis(), true)).code));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpState::IDLE),
                            static_cast<uint8_t>(pump.getState()));
    TEST_ASSERT_FALSE(pump.isRelayCommandedOn());
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_modes_predictive_not_ready_expired_and_duplicate_commands);
    RUN_TEST(test_runtime_limit_cooldown_rollover_emergency_stop_lockout_and_session);
    return UNITY_END();
}
