#include <string.h>
#include <unity.h>

#include "MenuManager.h"
#include "MockBoardHal.h"
#include "MockConfigurationStorage.h"
#include "MockGraphicalDisplay.h"
#include "PredictionEngine.h"
#include "PredictiveSimulator.h"
#include "PumpController.h"
#include "SafetyManager.h"
#include "SensorConfigurationService.h"
#include "SensorManager.h"

using namespace tankview::prediction;
using namespace tankview::safety;
using namespace tankview::pump;
using namespace tankview::sensors;
using namespace tankview::config;
using namespace tankview::ui;
using namespace tankview::display;
using namespace tankview::sim;
using namespace tankview::hal;

void setUp() {}
void tearDown() {}

void test_production_excludes_simulated_data_and_keeps_physical_predictive_disabled() {
    MockClock clk;
    SensorManager sm(clk);
    SafetyManager prodSafety(clk, sm, nullptr, nullptr, nullptr, nullptr,
                             false /* production */);
    prodSafety.init(SafetyPolicyConfig::createProductionDefault());

    // Production PredictionEngine MUST reject SIMULATED records!
    PredictionEngine prodEng(clk);
    PredictionEngineConfig pcfg = PredictionEngineConfig::createProductionDefault();
    pcfg.primarySensor          = SensorType::PRESSURE_HX710;
    pcfg.tankGeometryValid      = true;
    pcfg.tankCapacityLiters     = 1000.0f;
    pcfg.calibrationValid       = true;
    pcfg.isSimulationInstance   = false;
    pcfg.allowSimulatedTraining = true;  // Attempted override MUST be forced false in production!
    prodEng.init(pcfg);

    PredictiveSimulator sim;
    TEST_ASSERT_FALSE(prodEng.ingestCompletedSession(
        sim.makeSimulatedSession(1U, SensorType::PRESSURE_HX710, 600UL, 30, 90, 600, 1U, 1U)));
    TEST_ASSERT_EQUAL_UINT32(0U, prodEng.getDurationModel().getMetadata().trainingSampleCount);

    // High-confidence proposal on physical relay MUST be rejected in production
    PredictivePumpingProposal prop{};
    prop.estimatedWaterLevelPct       = 25.0f;
    prop.lowerLevelBoundPct           = 22.0f;
    prop.upperLevelBoundPct           = 28.0f;
    prop.predictionConfidencePct      = 95.0f;
    prop.predictionAgeMs              = 1000UL;
    prop.proposedDurationSec          = 300UL;
    prop.maxPermittedDurationSec      = 600UL;
    prop.supportingHistoryCycles      = 20U;
    prop.modelReady                   = true;
    prop.independentOverflowAvailable = true;
    prop.dryRunProtectionAvailable    = true;
    prop.isPhysicalRelay              = true;

    const PredictiveAuthorizationResult auth = prodSafety.evaluatePredictiveProposal(prop);
    TEST_ASSERT_FALSE(auth.permitted);
    TEST_ASSERT_EQUAL(static_cast<int>(PredictiveRejectionReason::PREDICTIVE_MODE_DISABLED),
                      static_cast<int>(auth.reason));
}

void test_safety_manager_rejects_expired_uncertain_critical_and_missing_hw_proposals() {
    MockClock clk;
    clk.setMillis(50000UL);
    SensorManager sm(clk);

    // Isolated simulation safety instance (still refuses physical relays!)
    SafetyManager simSafety(clk, sm, nullptr, nullptr, nullptr, nullptr, true /* sim */);
    SafetyPolicyConfig pol          = SafetyPolicyConfig::createSimulationDefault();
    pol.simulationPredictiveAllowed = true;
    simSafety.init(pol);
    simSafety.setInstallationVerified(true);

    PredictivePumpingProposal base{};
    base.estimatedWaterLevelPct       = 25.0f;
    base.lowerLevelBoundPct           = 20.0f;
    base.upperLevelBoundPct           = 30.0f;
    base.predictionConfidencePct      = 88.0f;
    base.predictionAgeMs              = 2000UL;
    base.proposedDurationSec          = 240UL;
    base.maxPermittedDurationSec      = 600UL;
    base.supportingHistoryCycles      = 10U;
    base.modelRevision                = 5U;
    base.configRevision               = 1U;
    base.expiresAtMs                  = 90000UL;
    base.modelReady                   = true;
    base.highLevelSafetyActive        = false;
    base.independentOverflowAvailable = true;
    base.dryRunProtectionAvailable    = true;
    base.isPhysicalRelay              = false;

    // 1. Valid mock simulation proposal with independent overflow + dry-run -> permitted!
    TEST_ASSERT_TRUE(simSafety.evaluatePredictiveProposal(base).permitted);

    // 2. Physical relay flag ALWAYS prohibited even in simulation
    PredictivePumpingProposal phys = base;
    phys.isPhysicalRelay           = true;
    TEST_ASSERT_FALSE(simSafety.evaluatePredictiveProposal(phys).permitted);

    // 3. Expired recommendation rejected
    PredictivePumpingProposal exp = base;
    exp.expiresAtMs               = 40000UL;
    TEST_ASSERT_EQUAL(static_cast<int>(PredictiveRejectionReason::RECOMMENDATION_EXPIRED),
                      static_cast<int>(simSafety.evaluatePredictiveProposal(exp).reason));

    // 4. Excessive uncertainty rejected
    PredictivePumpingProposal unc = base;
    unc.lowerLevelBoundPct        = 10.0f;
    unc.upperLevelBoundPct        = 45.0f;
    TEST_ASSERT_EQUAL(static_cast<int>(PredictiveRejectionReason::EXCESSIVE_UNCERTAINTY),
                      static_cast<int>(simSafety.evaluatePredictiveProposal(unc).reason));

    // 5. Missing independent hardware protection rejected
    PredictivePumpingProposal noHw    = base;
    noHw.independentOverflowAvailable = false;
    TEST_ASSERT_EQUAL(
        static_cast<int>(PredictiveRejectionReason::INDEPENDENT_PROTECTION_UNAVAILABLE),
        static_cast<int>(simSafety.evaluatePredictiveProposal(noHw).reason));

    // 6. High-level safety indication overrides prediction
    PredictivePumpingProposal hi = base;
    hi.highLevelSafetyActive     = true;
    TEST_ASSERT_EQUAL(static_cast<int>(PredictiveRejectionReason::HIGH_LEVEL_SAFETY_ACTIVE),
                      static_cast<int>(simSafety.evaluatePredictiveProposal(hi).reason));

    // 7. Active lockout/critical fault overrides high-confidence prediction
    simSafety.triggerEmergencyStop(50000UL);
    TEST_ASSERT_EQUAL(static_cast<int>(PredictiveRejectionReason::LOCKOUT_ACTIVE),
                      static_cast<int>(simSafety.evaluatePredictiveProposal(base).reason));
}

void test_sensor_failure_fallback_pipeline_and_no_direct_relay_control() {
    MockClock clk;
    SensorManager sm(clk);
    SafetyManager prodSafety(clk, sm, nullptr, nullptr, nullptr, nullptr, false);
    prodSafety.init(SafetyPolicyConfig::createProductionDefault());

    PredictionEngine simEng(clk);
    PredictionEngineConfig cfg = PredictionEngineConfig::createProductionDefault();
    cfg.primarySensor          = SensorType::PRESSURE_HX710;
    cfg.tankGeometryValid      = true;
    cfg.tankCapacityLiters     = 1000.0f;
    cfg.calibrationValid       = true;
    cfg.installationVerified   = true;
    cfg.configRevision         = 1U;
    cfg.calibrationRevision    = 1U;
    cfg.isSimulationInstance   = true;
    cfg.allowSimulatedTraining = true;
    simEng.init(cfg);

    PredictiveSimulator sim;
    sim.runScenario(PredictiveScenario::NORMAL_PRESSURE_CYCLES, simEng, 10U);

    // Anchor at 35%, then primary sensor fails while draining to ~25%
    LiveControlObservation live{};
    live.timestampMs            = 1000UL;
    live.activeSensorType       = SensorType::PRESSURE_HX710;
    live.directMeasurementValid = true;
    live.hasLevelPct            = true;
    live.measuredLevelPct       = 35.0f;
    live.hasVolumeLiters        = true;
    live.measuredVolumeLiters   = 350.0f;
    live.sensorUncertaintyPct   = 2.0f;
    simEng.stepEvaluation(live, &prodSafety);

    live.timestampMs            = 3601000UL;
    live.directMeasurementValid = false;
    simEng.stepEvaluation(live, &prodSafety);

    const PredictionTelemetrySnapshot& pt = simEng.getTelemetry();
    TEST_ASSERT_EQUAL(static_cast<int>(EstimationSource::ESTIMATED_WATER_BALANCE),
                      static_cast<int>(pt.levelSource));
    TEST_ASSERT_TRUE(pt.estimatedLevelAvailable);
    // Submitted to production SafetyManager -> MUST remain rejected!
    TEST_ASSERT_FALSE(pt.predictiveOperationAvailable);
    TEST_ASSERT_FALSE(pt.predictivePhysicalActivationAllowed);
}

void test_glcd_predictive_screens_and_confirmed_model_reset() {
    MockClock clk;
    MockRelay relay(true, true);
    relay.initSafeOff();
    SensorManager sm(clk);
    tankview::storage::MockConfigurationStorage cfgStore;
    SafetyManager safety(clk, sm, nullptr, nullptr, nullptr, nullptr, false);
    safety.init(SafetyPolicyConfig::createProductionDefault());
    PumpController pump(relay, clk, sm, safety, true);
    SensorConfigurationService cfgSvc(sm, pump, cfgStore);
    cfgSvc.loadOrApplyFactoryDefaults();

    PredictionEngine eng(clk);
    PredictionEngineConfig pcfg = PredictionEngineConfig::createProductionDefault();
    pcfg.primarySensor          = SensorType::FLOAT_SWITCH;
    pcfg.isSimulationInstance   = true;
    pcfg.allowSimulatedTraining = true;
    eng.init(pcfg);
    PredictiveSimulator sim;
    sim.runScenario(PredictiveScenario::NORMAL_FLOAT_CYCLES, eng, 8U);
    TEST_ASSERT_TRUE(eng.getFloatCycleModel().getMetadata().trainingSampleCount >= 8U);

    MenuManager menu(sm, pump, cfgSvc, clk);
    menu.attachSafetyServices(&safety);
    menu.attachPredictionEngine(&eng);

    MockGraphicalDisplay disp;
    disp.init();

    // Navigate HOME -> MAIN_MENU -> cursor 4 (Safety & Diag) -> cursor 9 (Predictive AI)
    menu.onButtonEvent({ButtonId::SW1, ButtonEventType::LONG_PRESS, 100U, 1000U});
    for (int i = 0; i < 4; ++i) {
        menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, 200U, 50U});
    }
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, 300U, 50U});
    TEST_ASSERT_EQUAL(static_cast<int>(MenuView::SAFETY_MENU),
                      static_cast<int>(menu.getCurrentView()));

    for (int i = 0; i < 9; ++i) {
        menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, 400U, 50U});
    }
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, 500U, 50U});
    TEST_ASSERT_EQUAL(static_cast<int>(MenuView::PREDICTIVE_OVERVIEW),
                      static_cast<int>(menu.getCurrentView()));

    disp.clear();
    menu.render(disp, 600U);
    TEST_ASSERT_TRUE(disp.hasRenderedTextContaining("Predictive AI"));

    // SW2 -> PREDICTIVE_DETAILS (float-only must show Timing, never invented %)
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, 700U, 50U});
    TEST_ASSERT_EQUAL(static_cast<int>(MenuView::PREDICTIVE_DETAILS),
                      static_cast<int>(menu.getCurrentView()));
    disp.clear();
    menu.render(disp, 800U);
    TEST_ASSERT_TRUE(disp.hasRenderedTextContaining("Pred Details"));
    TEST_ASSERT_TRUE(disp.hasRenderedTextContaining("PhysPred:OFF"));
    TEST_ASSERT_TRUE(disp.hasRenderedTextContaining("Timing"));

    // Go back to SAFETY_MENU -> cursor 10 (Reset models) -> defaults to Cancel -> toggle -> Confirm
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::LONG_PRESS, 900U, 1000U});
    for (int i = 0; i < 10; ++i) {
        menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, 1000U, 50U});
    }
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, 1100U, 50U});
    TEST_ASSERT_EQUAL(static_cast<int>(MenuView::CONFIRMATION),
                      static_cast<int>(menu.getCurrentView()));
    TEST_ASSERT_FALSE(menu.isConfirmOptionHighlighted());  // Safe default: Cancel!

    menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, 1200U, 50U});
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, 1300U, 50U});
    TEST_ASSERT_EQUAL_UINT32(0U, eng.getFloatCycleModel().getMetadata().trainingSampleCount);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_production_excludes_simulated_data_and_keeps_physical_predictive_disabled);
    RUN_TEST(test_safety_manager_rejects_expired_uncertain_critical_and_missing_hw_proposals);
    RUN_TEST(test_sensor_failure_fallback_pipeline_and_no_direct_relay_control);
    RUN_TEST(test_glcd_predictive_screens_and_confirmed_model_reset);
    return UNITY_END();
}
