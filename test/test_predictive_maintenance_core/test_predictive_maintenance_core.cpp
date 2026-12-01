#include <math.h>
#include <string.h>
#include <unity.h>

#include "MockBoardHal.h"
#include "MockKeyValueStore.h"
#include "PredictiveMaintenanceEngine.h"

using namespace tankview;
using namespace tankview::hal;
using namespace tankview::maintenance;
using namespace tankview::sensors;
using namespace tankview::storage;
using namespace tankview::tank;

void setUp(void) {}
void tearDown(void) {}

namespace {

PumpSessionFeatureInput makeNominalSession(uint32_t uptimeSec, uint32_t durationSec,
                                           float startPct, float endPct, float volLiters,
                                           SensorType sensor = SensorType::PRESSURE_HX710,
                                           uint32_t cfgRev = 1UL, uint32_t calRev = 1UL) {
    PumpSessionFeatureInput in{};
    in.simulated             = false;
    in.interrupted           = false;
    in.incomplete            = false;
    in.calibrationInProgress = false;
    in.sensorSwitching       = false;
    in.manualAbnormal        = false;
    in.measurementValid      = true;
    in.calibrated            = true;
    in.physicallyVerified    = false;
    in.hitRuntimeLimit       = false;
    in.sensorType            = sensor;
    in.floatMode             = FloatControlMode::CABLE_HYSTERESIS;
    in.tankGeometry          = TankGeometryType::VERTICAL_CYLINDER;
    in.operatingMode         = 1U;
    in.configRevision        = cfgRev;
    in.calibrationRevision   = calRev;
    in.startThresholdPct     = 20.0f;
    in.stopThresholdPct      = 80.0f;
    in.hasLevels             = (sensor != SensorType::FLOAT_SWITCH);
    in.startLevelPct         = startPct;
    in.endLevelPct           = endPct;
    in.hasVolume             = (sensor != SensorType::FLOAT_SWITCH);
    in.volumeAddedLiters     = volLiters;
    in.durationSec           = durationSec;
    in.uncertaintyPct        = 1.5f;
    in.uptimeSec             = uptimeSec;
    return in;
}

}  // namespace

void test_capability_classification_and_hardware_honesty() {
    MockClock clk;
    PredictiveMaintenanceEngine eng(clk);
    eng.init();

    // Uncalibrated continuous sensor -> CALIBRATION_REQUIRED for pump monitoring
    eng.onConfigurationChanged(SensorType::PRESSURE_HX710, SensorType::NONE, false, 1UL, 1UL);
    auto caps = eng.getCapabilities();
    TEST_ASSERT_EQUAL(CapabilitySupportState::CAP_CALIBRATION_REQUIRED, caps.pumpPerformanceMonitoring);
    TEST_ASSERT_EQUAL(CapabilitySupportState::CAP_NOT_SUPPORTED, caps.secondarySensorCrossCheck);
    TEST_ASSERT_EQUAL(CapabilitySupportState::CAP_INSUFFICIENT_DATA, caps.timeOfDayPatternAnalysis);

    // Mandatory hardware honesty: all uninstalled electrical/flow/mechanical/dry-run sensors MUST be NOT_SUPPORTED
    TEST_ASSERT_EQUAL(CapabilitySupportState::CAP_NOT_SUPPORTED, caps.motorCurrentMonitoring);
    TEST_ASSERT_EQUAL(CapabilitySupportState::CAP_NOT_SUPPORTED, caps.supplyVoltageMonitoring);
    TEST_ASSERT_EQUAL(CapabilitySupportState::CAP_NOT_SUPPORTED, caps.electricalPowerMonitoring);
    TEST_ASSERT_EQUAL(CapabilitySupportState::CAP_NOT_SUPPORTED, caps.flowMeterVerification);
    TEST_ASSERT_EQUAL(CapabilitySupportState::CAP_NOT_SUPPORTED, caps.motorTemperatureMonitoring);
    TEST_ASSERT_EQUAL(CapabilitySupportState::CAP_NOT_SUPPORTED, caps.vibrationMonitoring);
    TEST_ASSERT_EQUAL(CapabilitySupportState::CAP_NOT_SUPPORTED, caps.contactorAuxiliaryFeedback);
    TEST_ASSERT_EQUAL(CapabilitySupportState::CAP_NOT_SUPPORTED, caps.independentDryRunHardware);
    TEST_ASSERT_EQUAL(CapabilitySupportState::CAP_NOT_SUPPORTED, caps.sourceWaterSensing);

    // Float switch mode -> abnormal depletion is PARTIALLY_SUPPORTED (binary intervals only, never volumetric!)
    eng.onConfigurationChanged(SensorType::FLOAT_SWITCH, SensorType::PRESSURE_HX710, true, 2UL, 1UL);
    caps = eng.getCapabilities();
    TEST_ASSERT_EQUAL(CapabilitySupportState::CAP_PARTIALLY_SUPPORTED, caps.abnormalDepletionAnalysis);
    TEST_ASSERT_EQUAL(CapabilitySupportState::CAP_SUPPORTED, caps.secondarySensorCrossCheck);

    // Disabled config -> analytical capabilities report DISABLED
    auto cfg = MaintenanceEngineConfig::createDefault();
    cfg.enabled = false;
    eng.setConfig(cfg);
    caps = eng.getCapabilities();
    TEST_ASSERT_EQUAL(CapabilitySupportState::CAP_DISABLED, caps.pumpPerformanceMonitoring);
    TEST_ASSERT_EQUAL(CapabilitySupportState::CAP_DISABLED, caps.excessiveCyclingDetection);
}

void test_cold_start_honesty_and_baseline_learning_lifecycle() {
    MockClock clk;
    PredictiveMaintenanceEngine eng(clk);
    eng.init();

    auto st = eng.getStatusSnapshot();
    TEST_ASSERT_EQUAL(BaselineReadinessState::BSTATE_UNTRAINED, st.pumpBaselineReadiness);
    TEST_ASSERT_EQUAL(HealthIndicator::HIND_UNKNOWN, st.overallHealth);
    TEST_ASSERT_EQUAL_STRING("LEARNING PATTERNS", st.glcdShortStatus);
    TEST_ASSERT_EQUAL_UINT8(0U, st.activeFindingCount);

    // Feed 4 nominal sessions (< DIAG_MIN_LEARNING_SESSIONS = 5) -> still learning, never declares HEALTHY yet
    for (uint32_t i = 0; i < 4UL; ++i) {
        clk.advanceMs(7200000UL);
        eng.onPumpSessionCompleted(makeNominalSession((i + 1UL) * 7200UL, 600UL, 20.0f, 80.0f, 1200.0f));
    }
    st = eng.getStatusSnapshot();
    TEST_ASSERT_TRUE(st.pumpBaselineReadiness == BaselineReadinessState::BSTATE_COLLECTING_DATA ||
                     st.pumpBaselineReadiness == BaselineReadinessState::BSTATE_LEARNING);
    TEST_ASSERT_EQUAL(HealthIndicator::HIND_UNKNOWN, st.overallHealth);

    // 5th comparable session -> READY & HEALTHY
    clk.advanceMs(7200000UL);
    eng.onPumpSessionCompleted(makeNominalSession(5UL * 7200UL, 600UL, 20.0f, 80.0f, 1200.0f));
    st = eng.getStatusSnapshot();
    TEST_ASSERT_EQUAL(BaselineReadinessState::BSTATE_READY, st.pumpBaselineReadiness);
    TEST_ASSERT_EQUAL(HealthIndicator::HIND_HEALTHY, st.overallHealth);
    TEST_ASSERT_EQUAL_STRING("SYSTEM NORMAL", st.glcdShortStatus);
    TEST_ASSERT_FLOAT_WITHIN(5.0f, 600.0f, st.baselineFillDurationSec);
}

void test_adaptive_baseline_protection_and_selective_invalidation() {
    MockClock clk;
    PredictiveMaintenanceEngine eng(clk);
    eng.init();

    // Establish 600 s baseline across 6 clean sessions
    for (uint32_t i = 0; i < 6UL; ++i) {
        clk.advanceMs(7200000UL);
        eng.onPumpSessionCompleted(makeNominalSession((i + 1UL) * 7200UL, 600UL, 20.0f, 80.0f, 1200.0f));
    }
    const float refBaseline = eng.getStatusSnapshot().baselineFillDurationSec;
    TEST_ASSERT_FLOAT_WITHIN(5.0f, 600.0f, refBaseline);

    // Inject 4 degraded sessions (900 s = +50%) -> long-term baseline must NOT be poisoned upward!
    for (uint32_t i = 0; i < 4UL; ++i) {
        clk.advanceMs(7200000UL);
        eng.onPumpSessionCompleted(makeNominalSession((7UL + i) * 7200UL, 900UL, 20.0f, 80.0f, 1200.0f));
    }
    const auto st = eng.getStatusSnapshot();
    TEST_ASSERT_FLOAT_WITHIN(20.0f, 600.0f, st.baselineFillDurationSec);
    TEST_ASSERT_TRUE(st.recentFillDurationSec > 700.0f);
    TEST_ASSERT_TRUE(st.activeFindingCount >= 1U);

    // Correlated pump performance signals (duration + rate) MUST group into ONE pump finding (no duplicate storm)
    size_t pumpPerfFindings = 0U;
    for (size_t i = 0; i < eng.getFindingCount(); ++i) {
        const auto* f = eng.getFindingAt(i);
        if (f && f->category == DiagnosticCategory::DCAT_PUMP_PERFORMANCE) {
            ++pumpPerfFindings;
        }
    }
    TEST_ASSERT_EQUAL_UINT32(1UL, static_cast<uint32_t>(pumpPerfFindings));

    // Acknowledging a finding MUST NOT clear the underlying condition or remove it from active findings
    const auto* f0 = eng.getFindingAt(0);
    TEST_ASSERT_NOT_NULL(f0);
    TEST_ASSERT_TRUE(eng.acknowledgeFinding(f0->findingId));
    TEST_ASSERT_EQUAL(FindingStatus::FSTAT_ACKNOWLEDGED, eng.findFindingById(f0->findingId)->status);
    TEST_ASSERT_TRUE(eng.getStatusSnapshot().activeFindingCount >= 1U);

    // Selective invalidation on pump replacement invalidates pump baseline and pump findings
    eng.onConfigurationChanged(SensorType::PRESSURE_HX710, SensorType::NONE, true, 2UL, 1UL, true);
    TEST_ASSERT_EQUAL(BaselineReadinessState::BSTATE_UNTRAINED,
                      eng.getStatusSnapshot().pumpBaselineReadiness);
    TEST_ASSERT_EQUAL(FindingStatus::FSTAT_INVALIDATED, eng.findFindingById(f0->findingId)->status);
}

void test_session_eligibility_and_simulated_data_isolation() {
    MockClock clk;
    PredictiveMaintenanceEngine eng(clk);
    eng.init();

    // Simulated, interrupted, incomplete, calibration-in-progress, uncalibrated continuous -> all excluded!
    auto sim = makeNominalSession(1000UL, 1200UL, 20.0f, 80.0f, 1200.0f);
    sim.simulated = true;
    eng.onPumpSessionCompleted(sim);

    auto inter = makeNominalSession(2000UL, 200UL, 20.0f, 40.0f, 400.0f);
    inter.interrupted = true;
    eng.onPumpSessionCompleted(inter);

    auto uncal = makeNominalSession(3000UL, 600UL, 20.0f, 80.0f, 1200.0f);
    uncal.calibrated = false;
    eng.onPumpSessionCompleted(uncal);

    auto calBusy = makeNominalSession(4000UL, 600UL, 20.0f, 80.0f, 1200.0f);
    calBusy.calibrationInProgress = true;
    eng.onPumpSessionCompleted(calBusy);

    const auto st = eng.getStatusSnapshot();
    TEST_ASSERT_EQUAL_UINT32(0UL, st.eligibleSessionsCount);
    TEST_ASSERT_EQUAL_UINT32(4UL, st.excludedSessionsCount);
    TEST_ASSERT_EQUAL_UINT8(0U, st.activeFindingCount);
}

void test_maintenance_scheduling_persistence_and_post_service_verification() {
    MockClock clk;
    MockKeyValueStore kv;
    kv.init();

    uint32_t recId = 0UL;
    {
        PredictiveMaintenanceEngine eng(clk, &kv);
        eng.init();
        eng.getScheduler().configureSchedule(MaintenanceCategory::MAINT_PUMP_INSPECTION, true,
                                             100UL, 200UL, 90U);

        // Exceed operating hours threshold -> due!
        eng.tick(105UL, 50UL, false, 0ULL);
        TEST_ASSERT_TRUE(eng.getStatusSnapshot().dueScheduleCount >= 1U);
        TEST_ASSERT_EQUAL_STRING("MAINTENANCE DUE", eng.getStatusSnapshot().glcdShortStatus);

        // Verify notification emitted and deduplicated within cooldown
        DiagnosticNotificationEvent ev{};
        TEST_ASSERT_TRUE(eng.popPendingNotification(ev));
        TEST_ASSERT_EQUAL(DiagnosticNotificationType::DNOTIF_MAINTENANCE_DUE, ev.type);

        // Log completed maintenance -> persisted to KV & starts 3-cycle post-maintenance verification
        TEST_ASSERT_TRUE(eng.recordMaintenance(MaintenanceCategory::MAINT_PUMP_INSPECTION, 105UL,
                                               50UL, false, 0ULL, 0UL, 1UL, "tech01",
                                               "Cleaned pump strainer", recId));
        TEST_ASSERT_TRUE(recId >= 1UL);
        TEST_ASSERT_TRUE(eng.getStatusSnapshot().postMaintenanceVerifying);
        TEST_ASSERT_EQUAL_UINT8(0U, eng.getStatusSnapshot().dueScheduleCount);
    }

    // Reload from KV after simulated controller reboot -> schedule last-completed & record preserved!
    PredictiveMaintenanceEngine restored(clk, &kv);
    restored.init();
    const auto* sched = restored.getScheduler().getSchedule(MaintenanceCategory::MAINT_PUMP_INSPECTION);
    TEST_ASSERT_NOT_NULL(sched);
    TEST_ASSERT_EQUAL_UINT32(105UL, sched->lastCompletedHours);
    TEST_ASSERT_TRUE(restored.getScheduler().getRecordCount() >= 1U);
    TEST_ASSERT_EQUAL_STRING("Cleaned pump strainer", restored.getScheduler().getRecordAt(0)->notes);
}

void test_prediction_residual_rejects_estimated_ground_truth() {
    MockClock clk;
    PredictiveMaintenanceEngine eng(clk);
    eng.init();

    // Feed 5 ground-truth evaluations (~20 s error)
    for (uint32_t i = 0; i < 5UL; ++i) {
        eng.onPredictionEvaluated(true, 620.0f, 600.0f, 1UL, (i + 1UL) * 3600UL);
    }
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 20.0f, eng.getStatusSnapshot().predictionMaeSec);

    // Feed huge errors marked directGroundTruthValid=false (estimated level) -> MUST be ignored!
    for (uint32_t i = 0; i < 4UL; ++i) {
        eng.onPredictionEvaluated(false, 200.0f, 900.0f, 1UL, (6UL + i) * 3600UL);
    }
    TEST_ASSERT_EQUAL_UINT8(0U, eng.getStatusSnapshot().activeFindingCount);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 20.0f, eng.getStatusSnapshot().predictionMaeSec);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_capability_classification_and_hardware_honesty);
    RUN_TEST(test_cold_start_honesty_and_baseline_learning_lifecycle);
    RUN_TEST(test_adaptive_baseline_protection_and_selective_invalidation);
    RUN_TEST(test_session_eligibility_and_simulated_data_isolation);
    RUN_TEST(test_maintenance_scheduling_persistence_and_post_service_verification);
    RUN_TEST(test_prediction_residual_rejects_estimated_ground_truth);
    return UNITY_END();
}
