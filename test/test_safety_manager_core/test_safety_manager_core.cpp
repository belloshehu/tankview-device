#include <stdio.h>
#include <unity.h>

#include "FloatSwitch/FloatSwitchSensor.h"
#include "MockBoardHal.h"
#include "MockConfigurationStorage.h"
#include "MockSystemHealthProvider.h"
#include "PressureHX710/PressureHx710Sensor.h"
#include "PumpController.h"
#include "ResistiveReed/ResistiveReedSensor.h"
#include "SafetyManager.h"
#include "SensorConfigurationService.h"
#include "SensorManager.h"
#include "SystemHealthMonitor.h"
#include "mock/FaultInjectionScenarios.h"
#include "mock/SensorSimulation.h"

using namespace tankview;
using namespace tankview::hal;
using namespace tankview::sensors;
using namespace tankview::sensors::sim;
using namespace tankview::pump;
using namespace tankview::safety;
using namespace tankview::fault;
using namespace tankview::storage;
using namespace tankview::config;
using namespace tankview::syshealth;
using namespace tankview::diagnostics;

namespace {

struct SafetyTestRig {
    MockClock                       clock;
    MockGpio                        gpio;
    MockAdc                         adc;
    MockHx710Bus                    hx710;
    MockRelay                       relay;
    MockWatchdog                    wdt;
    MockSystemHealthProvider        sysProv;
    SystemHealthMonitor             sysHealth;
    UnavailableDryRunProvider       dryRun;
    UnavailablePumpFeedbackProvider feedback;
    MockConfigurationStorage        storage;

    PressureHx710Sensor             pressure;
    ResistiveReedSensor             reed;
    FloatSwitchSensor               floatSens;
    SensorManager                   sensorMgr;
    SafetyManager                   safetyMgr;
    PumpController                  pumpCtrl;
    SensorConfigurationService      cfgSvc;
    TankSensorSimulator             sim;

    explicit SafetyTestRig(bool simMode = true, bool physicalRelay = false)
        : relay(true, physicalRelay /* safetyLockedOff if physical */),
          sysHealth(sysProv, clock, &wdt),
          pressure(1U, hx710, clock, simMode ? MeasurementSource::SIMULATED : MeasurementSource::MEASURED),
          reed(2U, adc, clock, simMode ? MeasurementSource::SIMULATED : MeasurementSource::MEASURED),
          floatSens(3U, gpio, clock, simMode ? MeasurementSource::SIMULATED : MeasurementSource::MEASURED),
          sensorMgr(clock),
          safetyMgr(clock, sensorMgr, &sysHealth, &dryRun, &feedback, nullptr, simMode),
          pumpCtrl(relay, clock, sensorMgr, safetyMgr, physicalRelay),
          cfgSvc(sensorMgr, pumpCtrl, storage, nullptr),
          sim(clock, gpio, adc, hx710) {
        adc.init();
        hx710.init(board_config::PRESSURE_DATA_PIN, board_config::PRESSURE_CLK_PIN);
        wdt.init(5U);
        sysHealth.init();
        sensorMgr.attachSensors(&pressure, &reed, &floatSens);
        safetyMgr.init(simMode ? SafetyPolicyConfig::createSimulationDefault()
                               : SafetyPolicyConfig::createProductionDefault());
        safetyMgr.setImmediateShutdownHandler(
            [](void* ctx, const char* reason) {
                static_cast<PumpController*>(ctx)->emergencyStop(PumpCommandSource::SAFETY_MANAGER,
                                                                 reason);
            },
            &pumpCtrl);
    }

    SafetyDecision evalSafety(bool configValid = true, bool corrupted = false, bool storErr = false) {
        const PumpTelemetrySnapshot pt = pumpCtrl.getTelemetrySnapshot();
        SafetyEvaluationInput in{};
        in.pumpTelemetry              = pt;
        in.activeSessionId            = 1U;
        in.configValid                = configValid;
        in.configCorrupted            = corrupted;
        in.storageError               = storErr;
        in.configInProgress           = (pt.pumpState == PumpState::CONFIGURATION_PENDING);
        in.configuredMaxRuntimeSec    = pumpCtrl.getConfig().maxContinuousRuntimeSec;
        in.configuredMaxStartsPerHour = pumpCtrl.getConfig().maxStartsPerHour;
        return safetyMgr.evaluate(in);
    }
};

}  // namespace

void setUp() {}
void tearDown() {}

void test_production_default_deny_and_simulation_physical_barrier() {
    // 1. Production SafetyManager strictly prohibits physical relay even if installation verified
    SafetyTestRig prod(false /* production */, true /* physicalRelay */);
    prod.cfgSvc.loadOrApplyFactoryDefaults();
    prod.safetyMgr.setInstallationVerified(true);
    prod.pumpCtrl.setInstallationVerified(true);

    // Even attempting to mutate policy to enable physical relay or predictive fails validation!
    SafetyPolicyConfig badPol = SafetyPolicyConfig::createProductionDefault();
    badPol.productionPhysicalRelayAllowed = true;
    TEST_ASSERT_FALSE(badPol.validate());
    badPol = SafetyPolicyConfig::createProductionDefault();
    badPol.predictiveActivationAllowed = true;
    TEST_ASSERT_FALSE(badPol.validate());

    SafetyAuthorizationContext ctx{};
    ctx.configValid          = true;
    ctx.installationVerified = true;
    ctx.isPhysicalRelay      = true;
    ctx.activeMeasurement    = &prod.sensorMgr.getActiveMeasurement();
    const SafetyAuthorizationResult res = prod.safetyMgr.authorizeStart(ctx);
    TEST_ASSERT_FALSE(res.permitted);
    TEST_ASSERT_EQUAL(SafetyRejectionReason::PRODUCTION_RELAY_PROHIBITED, res.reason);

    // 2. Simulation SafetyManager ALSO strictly refuses ctx.isPhysicalRelay == true!
    SafetyTestRig simRig(true /* sim */, false);
    ctx.isPhysicalRelay = true;
    const SafetyAuthorizationResult simBarrier = simRig.safetyMgr.authorizeStart(ctx);
    TEST_ASSERT_FALSE(simBarrier.permitted);
    TEST_ASSERT_EQUAL(SafetyRejectionReason::PRODUCTION_RELAY_PROHIBITED, simBarrier.reason);

    // 3. Production SafetyManager rejects SIMULATED measurement source
    SensorMeasurement fakeMeas{};
    fakeMeas.source           = MeasurementSource::SIMULATED;
    fakeMeas.measurementValid = true;
    ctx.isPhysicalRelay       = false;
    ctx.activeMeasurement     = &fakeMeas;
    const SafetyAuthorizationResult simReject = prod.safetyMgr.authorizeStart(ctx);
    TEST_ASSERT_FALSE(simReject.permitted);
    TEST_ASSERT_EQUAL(SafetyRejectionReason::SIMULATED_SOURCE_FORBIDDEN, simReject.reason);
}

void test_emergency_shutdown_priority_latency_lockout_and_controlled_recovery() {
    SafetyTestRig rig(true, false);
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
    rig.safetyMgr.setInstallationVerified(true);
    rig.pumpCtrl.setInstallationVerified(true);

    PumpConfiguration pcfg = PumpConfiguration::createSafeDefault();
    pcfg.thresholdBasis    = ThresholdBasis::WATER_LEVEL_PERCENT;
    pcfg.minRestartIntervalSec = 5UL;
    rig.pumpCtrl.init(pcfg, PumpMode::MANUAL, 1U);

    // Advance past boot cooldown and populate healthy 20% pressure readings
    rig.sim.setLevelPercent(20.0f);
    for (int i = 0; i < 6; ++i) {
        rig.clock.advanceMs(1500U);
        rig.sim.applyToHardwareMocks(static_cast<uint32_t>(i));
        rig.sensorMgr.poll();
    }
    rig.evalSafety();

    // Start manual pump in simulation
    const PumpCommand startCmd = PumpCommand::makeStart(1U, PumpCommandSource::PHYSICAL_BUTTON,
                                                        rig.clock.millis(), 300UL, true);
    const PumpCommandResult sr = rig.pumpCtrl.submitCommand(startCmd);
    TEST_ASSERT_EQUAL(PumpCommandResultCode::ACCEPTED, sr.code);
    TEST_ASSERT_EQUAL(PumpState::RUNNING, rig.pumpCtrl.getState());
    TEST_ASSERT_TRUE(rig.relay.isEnergized());

    // Trigger immediate emergency stop -> relay MUST cut OFF immediately & latch LOCKOUT
    rig.safetyMgr.triggerEmergencyStop(rig.clock.millis());
    TEST_ASSERT_FALSE(rig.relay.isEnergized());
    TEST_ASSERT_EQUAL(PumpState::FAULT_LOCKOUT, rig.pumpCtrl.getState());
    TEST_ASSERT_EQUAL(SafetyState::LOCKOUT, rig.safetyMgr.getSafetyState());
    // Software shutdown latency measured deterministically (0 us on MockClock, bounded)
    TEST_ASSERT_TRUE(rig.safetyMgr.getLastShutdownLatencyUs() < 1000UL);

    // Unauthorized reset MUST fail
    TEST_ASSERT_FALSE(rig.safetyMgr.requestFaultReset(false));
    TEST_ASSERT_EQUAL(SafetyState::LOCKOUT, rig.safetyMgr.getSafetyState());

    // Sensor switch during lockout MUST NOT clear lockout (Section 19)!
    rig.pumpCtrl.enterConfigurationPending("switch");
    rig.pumpCtrl.exitConfigurationPending(pcfg, 2U, true);
    TEST_ASSERT_EQUAL(PumpState::FAULT_LOCKOUT, rig.pumpCtrl.getState());

    // Authorized reset enters RECOVERY_PENDING and NEVER directly energizes pump
    const PumpCommand rstCmd = PumpCommand::makeResetFault(2U, PumpCommandSource::PHYSICAL_BUTTON,
                                                           rig.clock.millis(), true);
    TEST_ASSERT_EQUAL(PumpCommandResultCode::ACCEPTED, rig.pumpCtrl.submitCommand(rstCmd).code);
    TEST_ASSERT_EQUAL(SafetyState::RECOVERY_PENDING, rig.safetyMgr.getSafetyState());
    TEST_ASSERT_FALSE(rig.relay.isEnergized());

    // Start during recovery cooldown is rejected, then allowed once cooldown expires
    const PumpCommand earlyStart = PumpCommand::makeStart(3U, PumpCommandSource::PHYSICAL_BUTTON,
                                                          rig.clock.millis(), 120UL, true);
    TEST_ASSERT_EQUAL(PumpCommandResultCode::RESTART_DELAY_ACTIVE,
                      rig.pumpCtrl.submitCommand(earlyStart).code);

    rig.clock.advanceMs(12000U);
    rig.sim.applyToHardwareMocks(10U);
    rig.sensorMgr.poll();
    const SafetyDecision postRec = rig.evalSafety();
    TEST_ASSERT_EQUAL(SafetyState::NORMAL, postRec.safetyState);
}

void test_predictive_safety_interface_remains_disabled() {
    SafetyTestRig rig(true, false);
    rig.safetyMgr.setInstallationVerified(true);

    PredictivePumpingProposal prop{};
    prop.estimatedWaterLevelPct  = 20.0f;
    prop.lowerLevelBoundPct      = 17.0f;
    prop.upperLevelBoundPct      = 23.0f;
    prop.predictionConfidencePct = 95.0f;
    prop.predictionAgeMs         = 1000U;
    prop.proposedDurationSec     = 120UL;
    prop.maxPermittedDurationSec = 300UL;
    prop.supportingHistoryCycles = 25U;
    prop.directSensorAvailable   = false;
    prop.modelRevision           = 1U;

    const PredictiveAuthorizationResult res = rig.safetyMgr.evaluatePredictiveProposal(prop);
    TEST_ASSERT_FALSE(res.permitted);
    TEST_ASSERT_EQUAL(PredictiveRejectionReason::PREDICTIVE_MODE_DISABLED, res.reason);
    TEST_ASSERT_EQUAL_UINT32(0UL, res.approvedMaxDurationSec);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_production_default_deny_and_simulation_physical_barrier);
    RUN_TEST(test_emergency_shutdown_priority_latency_lockout_and_controlled_recovery);
    RUN_TEST(test_predictive_safety_interface_remains_disabled);
    return UNITY_END();
}
