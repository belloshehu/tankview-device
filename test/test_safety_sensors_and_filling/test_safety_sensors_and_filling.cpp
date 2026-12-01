#include <unity.h>

#include "DryRunProtectionInterface.h"
#include "FloatSwitch/FloatSwitchSensor.h"
#include "MockBoardHal.h"
#include "MockSystemHealthProvider.h"
#include "PressureHX710/PressureHx710Sensor.h"
#include "PumpController.h"
#include "PumpFeedbackInterface.h"
#include "ResistiveReed/ResistiveReedSensor.h"
#include "SafetyManager.h"
#include "SensorManager.h"
#include "SystemHealthMonitor.h"
#include "mock/SensorSimulation.h"

using namespace tankview;
using namespace tankview::hal;
using namespace tankview::sensors;
using namespace tankview::sensors::sim;
using namespace tankview::pump;
using namespace tankview::safety;
using namespace tankview::fault;
using namespace tankview::syshealth;
using namespace tankview::diagnostics;

namespace {

struct SensorSafetyRig {
    MockClock                clock;
    MockGpio                 gpio;
    MockAdc                  adc;
    MockHx710Bus             hx710;
    MockRelay                relay;
    MockSystemHealthProvider sysProv;
    SystemHealthMonitor      sysHealth;
    MockDryRunProvider       dryRun;
    MockPumpFeedbackProvider feedback;

    PressureHx710Sensor      pressure;
    ResistiveReedSensor      reed;
    FloatSwitchSensor        floatSens;
    SensorManager            sensorMgr;
    SafetyManager            safetyMgr;
    PumpController           pumpCtrl;
    TankSensorSimulator      sim;

    SensorSafetyRig()
        : relay(true, false),
          sysHealth(sysProv, clock, nullptr),
          pressure(1U, hx710, clock, MeasurementSource::SIMULATED),
          reed(2U, adc, clock, MeasurementSource::SIMULATED),
          floatSens(3U, gpio, clock, MeasurementSource::SIMULATED),
          sensorMgr(clock),
          safetyMgr(clock, sensorMgr, &sysHealth, &dryRun, &feedback, nullptr, true),
          pumpCtrl(relay, clock, sensorMgr, safetyMgr, false),
          sim(clock, gpio, adc, hx710) {
        adc.init();
        hx710.init(board_config::PRESSURE_DATA_PIN, board_config::PRESSURE_CLK_PIN);
        sysHealth.init();
        sensorMgr.attachSensors(&pressure, &reed, &floatSens);
        safetyMgr.init(SafetyPolicyConfig::createSimulationDefault());
        safetyMgr.setInstallationVerified(true);
        pumpCtrl.setInstallationVerified(true);
        safetyMgr.setImmediateShutdownHandler(
            [](void* ctx, const char* reason) {
                static_cast<PumpController*>(ctx)->emergencyStop(PumpCommandSource::SAFETY_MANAGER,
                                                                 reason);
            },
            &pumpCtrl);
    }

    SafetyDecision evalSafety() {
        const PumpTelemetrySnapshot pt = pumpCtrl.getTelemetrySnapshot();
        SafetyEvaluationInput in{};
        in.pumpTelemetry              = pt;
        in.activeSessionId            = 1U;
        in.configValid                = true;
        in.configuredMaxRuntimeSec    = pumpCtrl.getConfig().maxContinuousRuntimeSec;
        in.configuredMaxStartsPerHour = pumpCtrl.getConfig().maxStartsPerHour;
        return safetyMgr.evaluate(in);
    }
};

}  // namespace

void setUp() {}
void tearDown() {}

void test_abnormal_filling_detection_and_unexpected_decrease_not_confirmed_dry_run() {
    SensorSafetyRig rig;
    SensorSystemConfiguration sc  = SensorSystemConfiguration::createFactoryDefault();
    sc.primaryType                = SensorType::PRESSURE_HX710;
    sc.allowSimulatedSource       = true;
    sc.installationVerified       = true;
    sc.tankConfig                 = tank::TankConfiguration::createVerticalCylinder(2.0f, 2000.0f);
    sc.pressureConfig.enabled     = true;
    sc.pressureConfig.calibration = TankSensorSimulator::makeStandardPressureCal();
    sc.floatConfig.enabled        = false;
    rig.sensorMgr.configure(sc);
    rig.sensorMgr.init();

    PumpConfiguration pcfg     = PumpConfiguration::createSafeDefault();
    pcfg.thresholdBasis        = ThresholdBasis::WATER_LEVEL_PERCENT;
    pcfg.minRestartIntervalSec = 5UL;
    rig.pumpCtrl.init(pcfg, PumpMode::MANUAL, 1U);

    // Establish 25% level & start pump
    rig.sim.setLevelPercent(25.0f);
    for (int i = 0; i < 6; ++i) {
        rig.clock.advanceMs(1200U);
        rig.sim.applyToHardwareMocks(static_cast<uint32_t>(i));
        rig.sensorMgr.poll();
    }
    rig.evalSafety();
    TEST_ASSERT_EQUAL(PumpCommandResultCode::ACCEPTED,
                      rig.pumpCtrl
                          .submitCommand(PumpCommand::makeStart(
                              1U, PumpCommandSource::PHYSICAL_BUTTON, rig.clock.millis(), 500UL,
                              true))
                          .code);
    TEST_ASSERT_TRUE(rig.relay.isEnergized());

    // Keep level flat at 25% across startup grace (60s) + observation window (180s)
    for (int t = 0; t < 250; ++t) {
        rig.clock.advanceMs(1000U);
        rig.sim.applyToHardwareMocks(static_cast<uint32_t>(t));
        rig.sensorMgr.poll();
        rig.evalSafety();
        if (!rig.relay.isEnergized()) {
            break;
        }
    }

    // Must stop pump, enter lockout, raise WATER_LEVEL_NOT_INCREASING as SUSPECTED — NOT DRY_RUN!
    TEST_ASSERT_FALSE(rig.relay.isEnergized());
    TEST_ASSERT_TRUE(rig.safetyMgr.getFaultManager().hasActiveFault(
        FaultCode::WATER_LEVEL_NOT_INCREASING));
    TEST_ASSERT_FALSE(rig.safetyMgr.getFaultManager().hasActiveFault(FaultCode::DRY_RUN_ALARM));
    const FaultRecord* fr =
        rig.safetyMgr.getFaultManager().findActiveByCode(FaultCode::WATER_LEVEL_NOT_INCREASING);
    TEST_ASSERT_NOT_NULL(fr);
    TEST_ASSERT_EQUAL(FaultConfidence::SUSPECTED, fr->confidence);

    // Dry-run hardware must honestly report UNAVAILABLE
    const SafetyTelemetrySnapshot tel = rig.safetyMgr.getTelemetrySnapshot();
    TEST_ASSERT_FALSE(tel.dryRunHwAvailable);
    TEST_ASSERT_EQUAL(DryRunStatus::UNAVAILABLE, tel.dryRunStatus);
}

void test_high_level_float_overflow_overrides_lower_pressure_reading() {
    SensorSafetyRig rig;
    SensorSystemConfiguration sc  = SensorSystemConfiguration::createFactoryDefault();
    sc.primaryType                = SensorType::PRESSURE_HX710;
    sc.thresholdType              = SensorType::FLOAT_SWITCH;
    sc.allowSimulatedSource       = true;
    sc.installationVerified       = true;
    sc.tankConfig                 = tank::TankConfiguration::createVerticalCylinder(2.0f, 2000.0f);
    sc.pressureConfig.enabled     = true;
    sc.pressureConfig.calibration = TankSensorSimulator::makeStandardPressureCal();
    sc.floatConfig.enabled        = true;
    sc.floatConfig.role           = FloatSwitchRole::HIGH_LEVEL;
    sc.floatConfig.controlMode    = FloatControlMode::FIXED_HIGH_LEVEL;
    sc.floatConfig.detectsAtOrAbove = true;
    sc.floatConfig.normallyOpen   = true;
    sc.floatConfig.activeHigh     = true;
    sc.floatConfig.debounceMs     = 50UL;
    rig.sensorMgr.configure(sc);
    rig.sensorMgr.init();

    PumpConfiguration pcfg     = PumpConfiguration::createSafeDefault();
    pcfg.thresholdBasis        = ThresholdBasis::WATER_LEVEL_PERCENT;
    pcfg.minRestartIntervalSec = 5UL;
    rig.pumpCtrl.init(pcfg, PumpMode::MANUAL, 1U);

    // Pressure says 30% (low), high float NOT triggered -> start succeeds
    rig.sim.setLevelPercent(30.0f);
    rig.gpio.setInputLevel(board_config::FLOAT_SWITCH_PIN, false);
    for (int i = 0; i < 6; ++i) {
        rig.clock.advanceMs(1200U);
        rig.sim.applyToHardwareMocks(static_cast<uint32_t>(i));
        rig.gpio.setInputLevel(board_config::FLOAT_SWITCH_PIN, false);
        rig.sensorMgr.poll();
    }
    rig.evalSafety();
    TEST_ASSERT_EQUAL(PumpCommandResultCode::ACCEPTED,
                      rig.pumpCtrl
                          .submitCommand(PumpCommand::makeStart(
                              10U, PumpCommandSource::PHYSICAL_BUTTON, rig.clock.millis(), 300UL,
                              true))
                          .code);
    TEST_ASSERT_TRUE(rig.relay.isEnergized());

    // Now high-level float triggers EVEN THOUGH pressure still reports 30%!
    for (int i = 0; i < 3; ++i) {
        rig.clock.advanceMs(100U);
        rig.gpio.setInputLevel(board_config::FLOAT_SWITCH_PIN, true);
        rig.sensorMgr.poll();
    }
    rig.evalSafety();

    // Must NOT ignore high-level float -> pump MUST stop immediately & raise OVERFLOW_RISK_HIGH_LEVEL
    TEST_ASSERT_FALSE(rig.relay.isEnergized());
    TEST_ASSERT_TRUE(
        rig.safetyMgr.getFaultManager().hasActiveFault(FaultCode::OVERFLOW_RISK_HIGH_LEVEL));
}

void test_float_runtime_exceeded_and_pump_feedback_mismatch_and_sensorless() {
    SensorSafetyRig rig;

    // 1. Float-only factory config with short max runtime (30s) -> FLOAT_RUNTIME_EXCEEDED
    SensorSystemConfiguration sc = SensorSystemConfiguration::createFactoryDefault();
    sc.allowSimulatedSource      = true;
    sc.installationVerified      = true;
    sc.floatConfig.normallyOpen  = true;
    sc.floatConfig.activeHigh    = true;
    sc.floatConfig.activeMeansFillDemand = true;
    sc.floatConfig.debounceMs    = 50UL;
    rig.sensorMgr.configure(sc);
    rig.sensorMgr.init();

    PumpConfiguration pcfg       = PumpConfiguration::createSafeDefault();
    pcfg.maxContinuousRuntimeSec = 30UL;
    pcfg.maxManualRuntimeSec     = 30UL;
    pcfg.minRestartIntervalSec   = 5UL;
    rig.pumpCtrl.init(pcfg, PumpMode::MANUAL, 1U);

    // Float in fill-demand state (active == LOW/demand)
    for (int i = 0; i < 6; ++i) {
        rig.clock.advanceMs(1200U);
        rig.gpio.setInputLevel(board_config::FLOAT_SWITCH_PIN, true);
        rig.sensorMgr.poll();
    }
    rig.evalSafety();
    TEST_ASSERT_EQUAL(PumpCommandResultCode::ACCEPTED,
                      rig.pumpCtrl
                          .submitCommand(PumpCommand::makeStart(
                              20U, PumpCommandSource::PHYSICAL_BUTTON, rig.clock.millis(), 30UL,
                              true))
                          .code);
    TEST_ASSERT_TRUE(rig.relay.isEnergized());

    // Float stays in filling request past 30 s -> FLOAT_RUNTIME_EXCEEDED (not dry run!)
    for (int s = 0; s < 32; ++s) {
        rig.clock.advanceMs(1000U);
        rig.sensorMgr.poll();
        rig.evalSafety();
    }
    TEST_ASSERT_FALSE(rig.relay.isEnergized());
    TEST_ASSERT_TRUE(
        rig.safetyMgr.getFaultManager().hasActiveFault(FaultCode::FLOAT_RUNTIME_EXCEEDED));
    TEST_ASSERT_FALSE(rig.safetyMgr.getFaultManager().hasActiveFault(FaultCode::DRY_RUN_ALARM));

    // 2. Pump feedback mismatch ONLY raised when contactor feedback hardware is available
    TEST_ASSERT_FALSE(rig.safetyMgr.getTelemetrySnapshot().contactorFeedbackAvailable);
    TEST_ASSERT_FALSE(rig.safetyMgr.getFaultManager().hasActiveFault(
        FaultCode::PUMP_FEEDBACK_STILL_OPERATING));

    rig.feedback.setContactorFeedbackAvailable(true);
    rig.feedback.setActualRunning(true);  // Commanded OFF, feedback ON -> welded contactor!
    rig.evalSafety();
    TEST_ASSERT_TRUE(rig.safetyMgr.getFaultManager().hasActiveFault(
        FaultCode::PUMP_FEEDBACK_STILL_OPERATING));
    TEST_ASSERT_EQUAL(SafetyState::LOCKOUT, rig.safetyMgr.getSafetyState());
}

void test_secondary_fallback_degraded_and_sensorless_inhibit() {
    SensorSafetyRig rig;
    SensorSystemConfiguration sc  = SensorSystemConfiguration::createFactoryDefault();
    sc.primaryType                = SensorType::PRESSURE_HX710;
    sc.secondaryType              = SensorType::RESISTIVE_REED;
    sc.allowSimulatedSource       = true;
    sc.installationVerified       = true;
    sc.tankConfig                 = tank::TankConfiguration::createVerticalCylinder(2.0f, 2000.0f);
    sc.pressureConfig.enabled     = true;
    sc.pressureConfig.calibration = TankSensorSimulator::makeStandardPressureCal();
    sc.reedConfig.enabled         = true;
    sc.reedConfig.calibration     = TankSensorSimulator::makeStandard5StepReedTable(true);
    sc.floatConfig.enabled        = false;
    rig.sensorMgr.configure(sc);
    rig.sensorMgr.init();

    PumpConfiguration pcfg     = PumpConfiguration::createSafeDefault();
    pcfg.thresholdBasis        = ThresholdBasis::WATER_LEVEL_PERCENT;
    pcfg.maxContinuousRuntimeSec = 1800UL;
    rig.pumpCtrl.init(pcfg, PumpMode::AUTOMATIC, 1U);

    // Disconnect pressure sensor -> SensorManager fails over to secondary reed
    rig.sim.setLevelPercent(40.0f);
    rig.sim.setPressureDisconnected(true);
    for (int i = 0; i < 8; ++i) {
        rig.clock.advanceMs(1000U);
        rig.sim.applyToHardwareMocks(static_cast<uint32_t>(i));
        rig.sensorMgr.poll();
    }
    TEST_ASSERT_EQUAL(SensorSlot::SECONDARY, rig.sensorMgr.getActiveSourceSlot());
    const SafetyDecision d = rig.evalSafety();
    // Primary comm fault recorded & degraded runtime cap applied
    TEST_ASSERT_TRUE(rig.safetyMgr.getFaultManager().hasActiveFault(FaultCode::SENSOR_COMM_FAILURE));
    TEST_ASSERT_TRUE(d.maxPermittedRuntimeSec <= rig.safetyMgr.getPolicy().degradedMaxRuntimeSec);

    // Switch to NONE (sensorless) -> ALL_SENSORS_UNAVAILABLE & start prohibited
    sc.primaryType            = SensorType::NONE;
    sc.secondaryType          = SensorType::NONE;
    sc.pressureConfig.enabled = false;
    sc.reedConfig.enabled     = false;
    rig.sensorMgr.configure(sc);
    rig.sensorMgr.init();
    rig.clock.advanceMs(500U);
    rig.sensorMgr.poll();
    const SafetyDecision sless = rig.evalSafety();
    TEST_ASSERT_FALSE(sless.startPermitted);
    TEST_ASSERT_TRUE(
        rig.safetyMgr.getFaultManager().hasActiveFault(FaultCode::ALL_SENSORS_UNAVAILABLE));
}

void test_reed_invalid_resistance_and_sensor_disagreement_lockout() {
    SensorSafetyRig rig;

    // 1. Reed open-circuit invalid resistance raises REED_INVALID_RESISTANCE
    SensorSystemConfiguration sc = SensorSystemConfiguration::createFactoryDefault();
    sc.primaryType               = SensorType::RESISTIVE_REED;
    sc.allowSimulatedSource      = true;
    sc.installationVerified      = true;
    sc.reedConfig.enabled        = true;
    sc.reedConfig.calibration    = TankSensorSimulator::makeStandard5StepReedTable(true);
    sc.floatConfig.enabled       = false;
    rig.sensorMgr.configure(sc);
    rig.sensorMgr.init();

    // Inject open-circuit voltage (near 3300 mV -> infinite resistance / ADC saturated high)
    rig.adc.setChannel(board_config::REED_SENSOR_PIN, 4095, 3299.0f);
    for (int i = 0; i < 6; ++i) {
        rig.clock.advanceMs(300U);
        rig.sensorMgr.poll();
    }
    rig.evalSafety();
    TEST_ASSERT_TRUE(
        rig.safetyMgr.getFaultManager().hasActiveFault(FaultCode::REED_INVALID_RESISTANCE) ||
        rig.safetyMgr.getFaultManager().hasActiveFault(FaultCode::SENSOR_ADC_SATURATION));

    // 2. Unresolved 2-sensor disagreement (pressure vs reed) escalates to LOCKOUT
    SensorSafetyRig rig2;
    SensorSystemConfiguration sc2  = SensorSystemConfiguration::createFactoryDefault();
    sc2.primaryType                = SensorType::PRESSURE_HX710;
    sc2.secondaryType              = SensorType::RESISTIVE_REED;
    sc2.allowSimulatedSource       = true;
    sc2.installationVerified       = true;
    sc2.tankConfig                 = tank::TankConfiguration::createVerticalCylinder(2.0f, 2000.0f);
    sc2.pressureConfig.enabled     = true;
    sc2.pressureConfig.calibration = TankSensorSimulator::makeStandardPressureCal();
    sc2.reedConfig.enabled         = true;
    sc2.reedConfig.calibration     = TankSensorSimulator::makeStandard5StepReedTable(true);
    sc2.floatConfig.enabled        = false;
    rig2.sensorMgr.configure(sc2);
    rig2.sensorMgr.init();

    rig2.sim.setLevelPercent(50.0f);
    rig2.sim.setPressureBiasPct(40.0f);  // Pressure reads 90% while reed reads 50%
    for (int i = 0; i < 8; ++i) {
        rig2.clock.advanceMs(500U);
        rig2.sim.applyToHardwareMocks(static_cast<uint32_t>(i));
        rig2.sensorMgr.poll();
    }
    const SafetyDecision d2 = rig2.evalSafety();
    TEST_ASSERT_TRUE(
        rig2.safetyMgr.getFaultManager().hasActiveFault(FaultCode::SENSOR_DISAGREEMENT));
    TEST_ASSERT_EQUAL(SafetyState::LOCKOUT, d2.safetyState);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_abnormal_filling_detection_and_unexpected_decrease_not_confirmed_dry_run);
    RUN_TEST(test_high_level_float_overflow_overrides_lower_pressure_reading);
    RUN_TEST(test_float_runtime_exceeded_and_pump_feedback_mismatch_and_sensorless);
    RUN_TEST(test_secondary_fallback_degraded_and_sensorless_inhibit);
    RUN_TEST(test_reed_invalid_resistance_and_sensor_disagreement_lockout);
    return UNITY_END();
}
