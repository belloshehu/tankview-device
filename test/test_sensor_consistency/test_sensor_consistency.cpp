#include <unity.h>

#include "SensorConsistency.h"

using namespace tankview;
using namespace tankview::sensors;

void setUp() {}
void tearDown() {}

namespace {
SensorMeasurement makeContinuous(float pct, uint32_t ts) {
    SensorMeasurement m   = SensorMeasurement::createUnknown(1U, SensorType::PRESSURE_HX710);
    m.category            = MeasurementCategory::CONTINUOUS;
    m.source              = MeasurementSource::MEASURED;
    m.waterLevelPct       = OptionalFloat::some(pct);
    m.uncertaintyPct      = OptionalFloat::some(2.0f);
    m.minPossibleLevelPct = OptionalFloat::some(pct - 2.0f);
    m.maxPossibleLevelPct = OptionalFloat::some(pct + 2.0f);
    m.timestampMs         = ts;
    m.measurementValid    = true;
    m.health              = SensorHealthState::HEALTHY;
    return m;
}

SensorMeasurement makeDiscreteReed(float nom, float lo, float hi, uint32_t ts) {
    SensorMeasurement m   = SensorMeasurement::createUnknown(2U, SensorType::RESISTIVE_REED);
    m.category            = MeasurementCategory::DISCRETE;
    m.source              = MeasurementSource::MEASURED;
    m.waterLevelPct       = OptionalFloat::some(nom);
    m.minPossibleLevelPct = OptionalFloat::some(lo);
    m.maxPossibleLevelPct = OptionalFloat::some(hi);
    m.timestampMs         = ts;
    m.measurementValid    = true;
    m.health              = SensorHealthState::HEALTHY;
    return m;
}

SensorMeasurement makeBinaryFloat(float thr, bool reached, uint32_t ts) {
    SensorMeasurement m   = SensorMeasurement::createUnknown(3U, SensorType::FLOAT_SWITCH);
    m.category            = MeasurementCategory::BINARY_THRESHOLD;
    m.source              = MeasurementSource::MEASURED;
    m.thresholdReached    = OptionalBool::some(reached);
    m.thresholdLevelPct   = OptionalFloat::some(thr);
    m.minPossibleLevelPct = OptionalFloat::some(reached ? thr : 0.0f);
    m.maxPossibleLevelPct = OptionalFloat::some(reached ? 100.0f : thr);
    m.timestampMs         = ts;
    m.measurementValid    = true;
    m.health              = SensorHealthState::HEALTHY;
    return m;
}
}  // namespace

void test_consistency_across_continuous_discrete_and_binary() {
    SensorConsistencyEvaluator eval;
    eval.configure({10.0f, 5.0f, 5.0f, 5000UL, 2U});

    // All three agree: pressure=52%, reed=[37.5, 62.5], float(<90%)
    const SensorMeasurement p = makeContinuous(52.0f, 1000U);
    const SensorMeasurement r = makeDiscreteReed(50.0f, 37.5f, 62.5f, 1000U);
    const SensorMeasurement f = makeBinaryFloat(90.0f, false, 1000U);

    const ConsistencyReport rep = eval.evaluate(&p, &r, &f, 1100U);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ConsistencyStatus::CONSISTENT),
                            static_cast<uint8_t>(rep.status));
    TEST_ASSERT_EQUAL_UINT8(3U, rep.comparedCount);
}

void test_two_sensor_disagreement_remains_unresolved_and_three_sensor_identifies_culprit() {
    SensorConsistencyEvaluator eval;
    eval.configure({10.0f, 5.0f, 5.0f, 5000UL, 2U});

    // Two sensors disagree: pressure=95%, float=<90% (not reached). Must NOT blame one arbitrarily!
    const SensorMeasurement pHigh = makeContinuous(96.0f, 1000U);
    const SensorMeasurement fLow  = makeBinaryFloat(90.0f, false, 1000U);

    eval.evaluate(&pHigh, nullptr, &fLow, 1100U);
    const ConsistencyReport twoRep = eval.evaluate(&pHigh, nullptr, &fLow, 1200U);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ConsistencyStatus::DISCREPANCY_CONFIRMED),
                            static_cast<uint8_t>(twoRep.status));
    TEST_ASSERT_TRUE(twoRep.unresolvedDisagreement);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorSlot::NONE),
                            static_cast<uint8_t>(twoRep.suspectedCulprit));

    // Add 3rd sensor (reed=[37.5, 62.5]) agreeing with float(<90%) -> PRIMARY pressure is culprit!
    eval.reset();
    const SensorMeasurement rMid = makeDiscreteReed(50.0f, 37.5f, 62.5f, 1500U);
    const SensorMeasurement pBad = makeContinuous(97.0f, 1500U);
    const SensorMeasurement fOk  = makeBinaryFloat(90.0f, false, 1500U);

    eval.evaluate(&pBad, &rMid, &fOk, 1600U);
    const ConsistencyReport threeRep = eval.evaluate(&pBad, &rMid, &fOk, 1700U);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ConsistencyStatus::DISCREPANCY_CONFIRMED),
                            static_cast<uint8_t>(threeRep.status));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorSlot::PRIMARY),
                            static_cast<uint8_t>(threeRep.suspectedCulprit));
    TEST_ASSERT_FALSE(threeRep.unresolvedDisagreement);
}

void test_stale_sensor_excluded_from_consistency_comparison() {
    SensorConsistencyEvaluator eval;
    eval.configure({10.0f, 5.0f, 5.0f, 1000UL, 1U});

    const SensorMeasurement pFresh = makeContinuous(50.0f, 5000U);
    const SensorMeasurement rStale = makeDiscreteReed(100.0f, 87.5f, 100.0f, 1000U);  // 4s old

    const ConsistencyReport rep = eval.evaluate(&pFresh, &rStale, nullptr, 5100U);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ConsistencyStatus::NOT_APPLICABLE),
                            static_cast<uint8_t>(rep.status));
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_consistency_across_continuous_discrete_and_binary);
    RUN_TEST(test_two_sensor_disagreement_remains_unresolved_and_three_sensor_identifies_culprit);
    RUN_TEST(test_stale_sensor_excluded_from_consistency_comparison);
    return UNITY_END();
}
