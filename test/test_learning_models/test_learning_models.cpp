#include <unity.h>

#include "ConsumptionModel.h"
#include "FillingDurationModel.h"
#include "FillingRateModel.h"
#include "FloatCycleModel.h"
#include "OnlineStatistics.h"

using namespace tankview::prediction;
using namespace tankview::sensors;

void setUp() {}
void tearDown() {}

void test_cold_start_duration_learning_session_grouping_and_outlier_resistance() {
    FillingDurationModel mdl(5U);
    mdl.configure(SensorType::PRESSURE_HX710, 1U, 1U, 5U);
    TEST_ASSERT_EQUAL(static_cast<int>(ModelState::UNTRAINED),
                      static_cast<int>(mdl.getMetadata().state));
    TEST_ASSERT_FALSE(mdl.getMetadata().ready);

    // Cold start -> COLLECTING_DATA -> LEARNING -> READY
    bool outlier = false;
    for (uint32_t i = 0U; i < 6U; ++i) {
        DurationObservation obs{};
        obs.durationSec         = 600UL + (i % 2U) * 10UL;
        obs.sensorType          = SensorType::PRESSURE_HX710;
        obs.hasStartLevel       = true;
        obs.startLevelPct       = 25.0f;
        obs.hasTargetLevel      = true;
        obs.targetLevelPct      = 90.0f;  // Deep fill bucket 0 (span 65%)
        obs.configRevision      = 1U;
        obs.calibrationRevision = 1U;
        obs.observedAtMs        = (i + 1U) * 60000UL;
        TEST_ASSERT_TRUE(mdl.update(obs, outlier));
        TEST_ASSERT_FALSE(outlier);
    }
    TEST_ASSERT_EQUAL(static_cast<int>(ModelState::READY),
                      static_cast<int>(mdl.getMetadata().state));
    TEST_ASSERT_TRUE(mdl.getMetadata().ready);

    // Single severe outlier must NOT corrupt the model
    DurationObservation spike{};
    spike.durationSec    = 2400UL;
    spike.sensorType     = SensorType::PRESSURE_HX710;
    spike.hasStartLevel  = true;
    spike.startLevelPct  = 25.0f;
    spike.hasTargetLevel = true;
    spike.targetLevelPct = 90.0f;
    spike.configRevision = 1U;
    spike.observedAtMs   = 500000UL;
    TEST_ASSERT_FALSE(mdl.update(spike, outlier));
    TEST_ASSERT_TRUE(outlier);
    TEST_ASSERT_EQUAL_UINT32(1U, mdl.getMetadata().outlierCount);

    const DurationPrediction p = mdl.predict(true, 25.0f, true, 90.0f);
    TEST_ASSERT_TRUE(p.available);
    TEST_ASSERT_FLOAT_WITHIN(30.0f, 605.0f, p.expectedSec);
    TEST_ASSERT_TRUE(p.lowerBoundSec < p.expectedSec);
    TEST_ASSERT_TRUE(p.upperBoundSec > p.expectedSec);

    // Sustained operating shift (3 consecutive higher samples) flags drift instead of ignoring forever
    for (uint32_t k = 0U; k < 3U; ++k) {
        DurationObservation shift = spike;
        shift.durationSec         = 950UL;
        shift.observedAtMs        = 600000UL + k * 10000UL;
        mdl.update(shift, outlier);
    }
    TEST_ASSERT_TRUE(mdl.isDriftDetected());
    TEST_ASSERT_EQUAL(static_cast<int>(ModelState::DEGRADED),
                      static_cast<int>(mdl.getMetadata().state));

    // Config/sensor change invalidates model
    mdl.configure(SensorType::RESISTIVE_REED, 2U, 1U, 5U);
    TEST_ASSERT_EQUAL(static_cast<int>(ModelState::INVALIDATED),
                      static_cast<int>(mdl.getMetadata().state));
    TEST_ASSERT_EQUAL(static_cast<int>(ModelInvalidationReason::SENSOR_TYPE_CHANGED),
                      static_cast<int>(mdl.getMetadata().invalidationReason));
}

void test_net_filling_rate_continuous_pressure_and_discrete_reed_intervals() {
    // 1. Calibrated pressure sensor
    FillingRateModel pRate(5U);
    pRate.configure(SensorType::PRESSURE_HX710, 1U, 1U, 5U);
    bool outlier = false;
    for (uint32_t i = 0U; i < 6U; ++i) {
        FillingRateObservation obs{};
        obs.sensorType                   = SensorType::PRESSURE_HX710;
        obs.durationSec                  = 600UL;  // 10 min
        obs.observedVolumeIncreaseLiters = 500.0f; // 50 L/min net
        obs.measurementUncertaintyPct    = 4.0f;
        obs.tankGeometryValid            = true;
        obs.calibrationValid             = true;
        obs.configRevision               = 1U;
        obs.calibrationRevision          = 1U;
        obs.observedAtMs                 = (i + 1U) * 10000UL;
        TEST_ASSERT_TRUE(pRate.update(obs, outlier));
    }
    const NetFillingRateEstimate pe = pRate.estimate();
    TEST_ASSERT_TRUE(pe.available);
    TEST_ASSERT_FALSE(pe.isVerifiedPumpFlow);  // Honest: net tank rate != verified flow meter
    TEST_ASSERT_FLOAT_WITHIN(2.0f, 50.0f, pe.nominalLitersPerMin);
    TEST_ASSERT_TRUE(pe.lowerLitersPerMin < pe.nominalLitersPerMin);
    TEST_ASSERT_TRUE(pe.upperLitersPerMin > pe.nominalLitersPerMin);

    // 2. Discrete reed sensor with interval volume bounds
    FillingRateModel rRate(5U);
    rRate.configure(SensorType::RESISTIVE_REED, 1U, 1U, 5U);
    for (uint32_t i = 0U; i < 5U; ++i) {
        FillingRateObservation obs{};
        obs.sensorType                   = SensorType::RESISTIVE_REED;
        obs.durationSec                  = 600UL;
        obs.observedVolumeIncreaseLiters = 400.0f;
        obs.hasIntervalBounds            = true;
        obs.minVolumeIncreaseLiters      = 320.0f;
        obs.maxVolumeIncreaseLiters      = 480.0f;
        obs.tankGeometryValid            = true;
        obs.calibrationValid             = true;
        obs.configRevision               = 1U;
        obs.calibrationRevision          = 1U;
        TEST_ASSERT_TRUE(rRate.update(obs, outlier));
    }
    const NetFillingRateEstimate re = rRate.estimate();
    TEST_ASSERT_TRUE(re.available);
    TEST_ASSERT_TRUE(re.isDiscreteIntervalBased);
    TEST_ASSERT_FLOAT_WITHIN(2.0f, 40.0f, re.nominalLitersPerMin);
    TEST_ASSERT_TRUE(re.lowerLitersPerMin <= 34.0f);
    TEST_ASSERT_TRUE(re.upperLitersPerMin >= 46.0f);

    // Uncalibrated observation rejected
    FillingRateObservation bad{};
    bad.sensorType                   = SensorType::PRESSURE_HX710;
    bad.durationSec                  = 600UL;
    bad.observedVolumeIncreaseLiters = 500.0f;
    bad.tankGeometryValid            = true;
    bad.calibrationValid             = false;
    TEST_ASSERT_FALSE(pRate.update(bad, outlier));
}

void test_float_switch_first_class_learning_and_honest_role_restrictions() {
    FloatCycleModel flt(5U);
    flt.configure(FloatControlMode::CABLE_HYSTERESIS, false, 0.0f, 1U, 1U, 5U);

    const FloatCycleCapabilities cap = flt.getCapabilities();
    TEST_ASSERT_TRUE(cap.supportsFillDuration);
    TEST_ASSERT_TRUE(cap.supportsDepletionInterval);
    TEST_ASSERT_TRUE(cap.supportsRefillFrequency);
    TEST_ASSERT_FALSE(cap.supportsBoundedVolumetricEstimate);
    TEST_ASSERT_FALSE(cap.supportsContinuousPercent);  // NEVER fabricate %

    bool outlier = false;
    for (uint32_t i = 0U; i < 6U; ++i) {
        FloatCycleObservation fill{};
        fill.controlMode       = FloatControlMode::CABLE_HYSTERESIS;
        fill.isFillCycle       = true;
        fill.durationSec       = 420UL;
        fill.completedNormally = true;
        fill.configRevision    = 1U;
        TEST_ASSERT_TRUE(flt.update(fill, outlier));

        FloatCycleObservation depl{};
        depl.controlMode       = FloatControlMode::CABLE_HYSTERESIS;
        depl.isFillCycle       = false;
        depl.durationSec       = 7200UL;
        depl.completedNormally = true;
        depl.configRevision    = 1U;
        TEST_ASSERT_TRUE(flt.update(depl, outlier));
    }

    const FloatCyclePrediction fp = flt.predict();
    TEST_ASSERT_TRUE(fp.fillDurationAvailable);
    TEST_ASSERT_TRUE(fp.depletionIntervalAvailable);
    TEST_ASSERT_TRUE(fp.refillFrequencyAvailable);
    TEST_ASSERT_FALSE(fp.boundedVolumeAvailable);  // Uncalibrated span volume -> NO liters!
    TEST_ASSERT_FLOAT_WITHIN(10.0f, 420.0f, fp.expectedFillDurationSec);
    TEST_ASSERT_FLOAT_WITHIN(100.0f, 7200.0f, fp.expectedDepletionIntervalSec);

    // Fixed high-level float must NOT claim fill duration or depletion interval support
    FloatCycleModel fixedHi(5U);
    fixedHi.configure(FloatControlMode::FIXED_HIGH_LEVEL, false, 0.0f, 1U, 1U, 5U);
    const FloatCycleCapabilities hiCap = fixedHi.getCapabilities();
    TEST_ASSERT_FALSE(hiCap.supportsFillDuration);
    TEST_ASSERT_FALSE(hiCap.supportsDepletionInterval);
}

void test_consumption_model_time_of_day_buckets_and_missing_wall_clock_fallback() {
    ConsumptionModel cm(4U);
    cm.configure(SensorType::PRESSURE_HX710, 1U, 1U, 4U);

    bool outlier = false;
    // Morning peak (hour 7 weekday): 200 L/h
    for (uint32_t i = 0U; i < 4U; ++i) {
        ConsumptionObservationInput obs{};
        obs.sensorType                  = SensorType::PRESSURE_HX710;
        obs.observationDurationSec      = 3600UL;
        obs.hasVolumeDropLiters         = true;
        obs.observedNetVolumeDropLiters = 200.0f;
        obs.wallClockValid              = true;
        obs.hourOfDay                   = 7U;
        obs.isWeekend                   = false;
        obs.configRevision              = 1U;
        obs.calibrationRevision         = 1U;
        TEST_ASSERT_TRUE(cm.update(obs, outlier));
    }
    // Midday quiet (hour 14 weekday): 60 L/h
    for (uint32_t i = 0U; i < 4U; ++i) {
        ConsumptionObservationInput obs{};
        obs.sensorType                  = SensorType::PRESSURE_HX710;
        obs.observationDurationSec      = 3600UL;
        obs.hasVolumeDropLiters         = true;
        obs.observedNetVolumeDropLiters = 60.0f;
        obs.wallClockValid              = true;
        obs.hourOfDay                   = 14U;
        obs.isWeekend                   = false;
        obs.configRevision              = 1U;
        obs.calibrationRevision         = 1U;
        TEST_ASSERT_TRUE(cm.update(obs, outlier));
    }

    // Hour 7 synced -> uses peak bucket
    const NetDepletionEstimate peak = cm.estimate(true, 7U, false);
    TEST_ASSERT_TRUE(peak.available);
    TEST_ASSERT_TRUE(peak.usedTimeOfDayBucket);
    TEST_ASSERT_TRUE(peak.dailyEstimateAvailable);
    TEST_ASSERT_FALSE(peak.isVerifiedHouseholdConsumption);
    TEST_ASSERT_FLOAT_WITHIN(15.0f, 200.0f, peak.nominalLitersPerHour);

    // Sparse hour 3 synced -> falls back to general model
    const NetDepletionEstimate sparse = cm.estimate(true, 3U, false);
    TEST_ASSERT_TRUE(sparse.available);
    TEST_ASSERT_FALSE(sparse.usedTimeOfDayBucket);

    // Unsynchronized wall clock -> disables daily calendar estimate & bucket lookup
    const NetDepletionEstimate unsynced = cm.estimate(false, 7U, false);
    TEST_ASSERT_TRUE(unsynced.available);
    TEST_ASSERT_FALSE(unsynced.usedTimeOfDayBucket);
    TEST_ASSERT_FALSE(unsynced.dailyEstimateAvailable);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_cold_start_duration_learning_session_grouping_and_outlier_resistance);
    RUN_TEST(test_net_filling_rate_continuous_pressure_and_discrete_reed_intervals);
    RUN_TEST(test_float_switch_first_class_learning_and_honest_role_restrictions);
    RUN_TEST(test_consumption_model_time_of_day_buckets_and_missing_wall_clock_fallback);
    return UNITY_END();
}
