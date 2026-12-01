#include <unity.h>

#include "MockBoardHal.h"
#include "PredictionConfidence.h"
#include "PredictionEngine.h"
#include "PredictionEvaluator.h"
#include "PredictiveSimulator.h"
#include "TimeToFullEstimator.h"
#include "TimeToRefillEstimator.h"
#include "WaterLevelEstimator.h"

using namespace tankview::prediction;
using namespace tankview::sensors;
using namespace tankview::sim;
using namespace tankview::hal;

void setUp() {}
void tearDown() {}

void test_water_level_estimation_uncertainty_growth_and_sensor_recovery_reconciliation() {
    WaterLevelEstimator est;

    // Anchor at 60% (600 L of 1000 L tank)
    est.anchorOrReconcileMeasured(60.0f, true, 600.0f, 1000.0f, 2.0f, false, 1000UL);
    TEST_ASSERT_EQUAL(static_cast<int>(EstimationSource::MEASURED),
                      static_cast<int>(est.getEstimate().source));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 60.0f, est.getEstimate().estimatedLevelPct);

    // Sensor fails; pump OFF; depletion 100 L/h for 1 hour -> expect ~50% (500 L)
    est.stepEstimate(3601000UL, false, false, false, 0.0f, 0.0f, 0.0f, true, 100.0f, 85.0f, 115.0f,
                     1U, false);
    TEST_ASSERT_TRUE(est.getEstimate().available);
    TEST_ASSERT_EQUAL(static_cast<int>(EstimationSource::ESTIMATED_WATER_BALANCE),
                      static_cast<int>(est.getEstimate().source));
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 50.0f, est.getEstimate().estimatedLevelPct);
    TEST_ASSERT_TRUE(est.getEstimate().uncertaintyHalfWidthPct > 2.0f);

    // Sensor recovers at 52% -> computes honest residual (+2%) and gives physical sensor precedence
    const ReconciliationResult rec =
        est.anchorOrReconcileMeasured(52.0f, true, 520.0f, 1000.0f, 2.0f, false, 3602000UL);
    TEST_ASSERT_TRUE(rec.reconciled);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 2.0f, rec.levelResidualPct);
    TEST_ASSERT_TRUE(rec.withinPredictedBounds);
    TEST_ASSERT_EQUAL(static_cast<int>(EstimationSource::MEASURED),
                      static_cast<int>(est.getEstimate().source));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 52.0f, est.getEstimate().estimatedLevelPct);

    // Excessive estimate age (> 4h) transitions honestly to UNKNOWN (never pretends reliable!)
    est.stepEstimate(3602000UL + (tankview::app_config::PRED_MAX_ESTIMATE_AGE_SEC + 60UL) * 1000UL,
                     false, false, false, 0.0f, 0.0f, 0.0f, true, 100.0f, 80.0f, 120.0f, 1U, false);
    TEST_ASSERT_FALSE(est.getEstimate().available);
    TEST_ASSERT_EQUAL(static_cast<int>(EstimationSource::UNKNOWN),
                      static_cast<int>(est.getEstimate().source));
    TEST_ASSERT_TRUE(est.getEstimate().unknownDueToExcessiveUncertainty);
}

void test_time_to_full_and_time_to_refill_intervals_and_rejections() {
    FillingRateModel rate(5U);
    FillingDurationModel dur(5U);
    FloatCycleModel flt(5U);
    ConsumptionModel cons(4U);

    rate.configure(SensorType::PRESSURE_HX710, 1U, 1U, 5U);
    cons.configure(SensorType::PRESSURE_HX710, 1U, 1U, 4U);

    bool out = false;
    for (uint32_t i = 0U; i < 6U; ++i) {
        FillingRateObservation ro{};
        ro.sensorType                   = SensorType::PRESSURE_HX710;
        ro.durationSec                  = 600UL;
        ro.observedVolumeIncreaseLiters = 600.0f;  // 60 L/min
        ro.measurementUncertaintyPct    = 5.0f;
        ro.tankGeometryValid            = true;
        ro.calibrationValid             = true;
        ro.configRevision               = 1U;
        ro.calibrationRevision          = 1U;
        rate.update(ro, out);

        ConsumptionObservationInput co{};
        co.sensorType                  = SensorType::PRESSURE_HX710;
        co.observationDurationSec      = 3600UL;
        co.hasVolumeDropLiters         = true;
        co.observedNetVolumeDropLiters = 100.0f;  // 100 L/h
        co.configRevision              = 1U;
        co.calibrationRevision         = 1U;
        cons.update(co, out);
    }

    // Remaining volume: target 90% (900 L) - current 300 L = 600 L @ 60 L/min = 600 s
    TimeToFullInput ttfIn{};
    ttfIn.primarySensor       = SensorType::PRESSURE_HX710;
    ttfIn.configValid         = true;
    ttfIn.calibrationValid    = true;
    ttfIn.tankVolumeAvailable = true;
    ttfIn.tankCapacityLiters  = 1000.0f;
    ttfIn.hasCurrentVolume    = true;
    ttfIn.currentVolumeLiters = 300.0f;
    ttfIn.targetLevelPct      = 90.0f;
    const TimeToFullResult ttf = TimeToFullEstimator::compute(ttfIn, rate, dur, flt);
    TEST_ASSERT_TRUE(ttf.available);
    TEST_ASSERT_FALSE(ttf.isSafetyAuthorizedRuntime);
    TEST_ASSERT_FLOAT_WITHIN(25.0f, 600.0f, ttf.expectedDurationSec);
    TEST_ASSERT_TRUE(ttf.lowerDurationSec < ttf.expectedDurationSec);
    TEST_ASSERT_TRUE(ttf.upperDurationSec > ttf.expectedDurationSec);

    // Reject when calibration missing
    ttfIn.calibrationValid = false;
    const TimeToFullResult ttfBad = TimeToFullEstimator::compute(ttfIn, rate, dur, flt);
    TEST_ASSERT_FALSE(ttfBad.available);
    TEST_ASSERT_EQUAL(static_cast<int>(PredictionUnavailableReason::CALIBRATION_MISSING),
                      static_cast<int>(ttfBad.unavailableReason));

    // Time-to-refill: current 700 L -> start threshold 30% (300 L) => 400 L @ 100 L/h = 4 h = 14400 s
    TimeToRefillInput ttrIn{};
    ttrIn.primarySensor       = SensorType::PRESSURE_HX710;
    ttrIn.configValid         = true;
    ttrIn.calibrationValid    = true;
    ttrIn.tankVolumeAvailable = true;
    ttrIn.tankCapacityLiters  = 1000.0f;
    ttrIn.hasCurrentVolume    = true;
    ttrIn.currentVolumeLiters = 700.0f;
    ttrIn.startThresholdPct   = 30.0f;
    const TimeToRefillResult ttr = TimeToRefillEstimator::compute(ttrIn, cons, flt);
    TEST_ASSERT_TRUE(ttr.available);
    TEST_ASSERT_FLOAT_WITHIN(200.0f, 14400.0f, ttr.expectedSec);
    TEST_ASSERT_TRUE(ttr.lowerBoundSec < ttr.expectedSec);
    TEST_ASSERT_TRUE(ttr.upperBoundSec > ttr.expectedSec);
}

void test_confidence_categories_and_chronological_walk_forward_simulation_accuracy() {
    MockClock clk;
    PredictionEngine simEngine(clk);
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
    simEngine.init(cfg);

    PredictiveSimulator sim(0x12345678UL);
    const SimulationMetricsReport rep =
        sim.runScenario(PredictiveScenario::NORMAL_PRESSURE_CYCLES, simEngine, 14U);
    TEST_ASSERT_EQUAL_UINT32(14U, rep.sessionsGenerated);
    TEST_ASSERT_TRUE(rep.modelReady);
    TEST_ASSERT_TRUE(rep.durationNormalizedMaePct < 10.0f);
    TEST_ASSERT_TRUE(rep.durationIntervalCoveragePct >= 75.0f);
    TEST_ASSERT_FLOAT_WITHIN(5.0f, 60.0f, rep.learnedFillRateLpm);
    TEST_ASSERT_FLOAT_WITHIN(15.0f, 90.0f, rep.learnedDepletionLph);

    // Pump degradation scenario must flag anomaly indicator
    PredictionEngine degEngine(clk);
    degEngine.init(cfg);
    const SimulationMetricsReport degRep =
        sim.runScenario(PredictiveScenario::PUMP_DEGRADATION, degEngine, 12U);
    TEST_ASSERT_TRUE(degRep.anomalyFlagged);
}

void test_simulated_float_and_reed_scenarios() {
    MockClock clk;
    PredictiveSimulator sim(0xCAFEBABEUL);

    // Float switch simulation
    PredictionEngine fltEng(clk);
    PredictionEngineConfig fcfg = PredictionEngineConfig::createProductionDefault();
    fcfg.primarySensor          = SensorType::FLOAT_SWITCH;
    fcfg.floatMode              = FloatControlMode::CABLE_HYSTERESIS;
    fcfg.installationVerified   = true;
    fcfg.configRevision         = 1U;
    fcfg.calibrationRevision    = 1U;
    fcfg.isSimulationInstance   = true;
    fcfg.allowSimulatedTraining = true;
    fltEng.init(fcfg);
    const SimulationMetricsReport frep =
        sim.runScenario(PredictiveScenario::NORMAL_FLOAT_CYCLES, fltEng, 12U);
    TEST_ASSERT_TRUE(frep.modelReady);
    TEST_ASSERT_TRUE(frep.durationNormalizedMaePct < 10.0f);
    TEST_ASSERT_FALSE(fltEng.getTelemetry().estimatedLevelAvailable);  // No fabricated %!

    // Reed switch simulation
    PredictionEngine reedEng(clk);
    PredictionEngineConfig rcfg = fcfg;
    rcfg.primarySensor          = SensorType::RESISTIVE_REED;
    rcfg.tankGeometryValid      = true;
    rcfg.tankCapacityLiters     = 1000.0f;
    rcfg.calibrationValid       = true;
    reedEng.init(rcfg);
    const SimulationMetricsReport rrep =
        sim.runScenario(PredictiveScenario::NORMAL_REED_CYCLES, reedEng, 12U);
    TEST_ASSERT_TRUE(rrep.modelReady);
    TEST_ASSERT_FLOAT_WITHIN(6.0f, 60.0f, rrep.learnedFillRateLpm);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_water_level_estimation_uncertainty_growth_and_sensor_recovery_reconciliation);
    RUN_TEST(test_time_to_full_and_time_to_refill_intervals_and_rejections);
    RUN_TEST(test_confidence_categories_and_chronological_walk_forward_simulation_accuracy);
    RUN_TEST(test_simulated_float_and_reed_scenarios);
    return UNITY_END();
}
