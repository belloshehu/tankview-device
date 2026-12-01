#include <unity.h>

#include "FaultManager.h"

using namespace tankview;
using namespace tankview::fault;

namespace {

FaultContextSnapshot makeCtx(bool simulated = true) {
    FaultContextSnapshot c{};
    c.configRevision   = 3U;
    c.sessionId        = 7U;
    c.simulated        = simulated;
    c.activeSensorType = sensors::SensorType::PRESSURE_HX710;
    c.sensorHealth     = sensors::SensorHealthState::HEALTHY;
    c.sensorLevelValid = true;
    c.sensorLevelPct   = 45.0f;
    c.pumpState        = pump::PumpState::IDLE;
    c.pumpRuntimeSec   = 12U;
    return c;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_fault_classification_severity_confidence_and_deduplication() {
    FaultManager fm;
    const FaultContextSnapshot ctx = makeCtx(true);

    // Raise suspected error fault (severity != confidence!)
    const uint32_t id1 = fm.raiseFault(FaultCode::WATER_LEVEL_NOT_INCREASING,
                                       FaultSeverity::ERROR, FaultConfidence::SUSPECTED,
                                       FaultSource::FILLING_EVALUATOR, 1000U, ctx, 0.0f, 180.0f,
                                       "no_rise");
    TEST_ASSERT_TRUE(id1 > 0U);
    TEST_ASSERT_EQUAL_UINT32(1U, fm.getActiveCount());

    const FaultRecord* r = fm.findActiveById(id1);
    TEST_ASSERT_NOT_NULL(r);
    TEST_ASSERT_EQUAL(FaultCategory::HYDRAULIC, r->category);
    TEST_ASSERT_EQUAL(FaultSeverity::ERROR, r->severity);
    TEST_ASSERT_EQUAL(FaultConfidence::SUSPECTED, r->confidence);
    TEST_ASSERT_TRUE(r->simulatedFault);
    TEST_ASSERT_EQUAL_UINT32(1000U, r->firstOccurrenceMs);
    TEST_ASSERT_EQUAL_UINT32(1000U, r->lastOccurrenceMs);
    TEST_ASSERT_EQUAL_UINT32(1U, r->occurrenceCount);

    // Re-occurrence preserves firstOccurrenceMs, updates lastOccurrenceMs & upgrades confidence
    const uint32_t id2 = fm.raiseFault(FaultCode::WATER_LEVEL_NOT_INCREASING,
                                       FaultSeverity::CRITICAL, FaultConfidence::PROBABLE,
                                       FaultSource::FILLING_EVALUATOR, 5000U, ctx, 0.0f, 240.0f);
    TEST_ASSERT_EQUAL_UINT32(id1, id2);
    TEST_ASSERT_EQUAL_UINT32(1000U, r->firstOccurrenceMs);
    TEST_ASSERT_EQUAL_UINT32(5000U, r->lastOccurrenceMs);
    TEST_ASSERT_EQUAL_UINT32(2U, r->occurrenceCount);
    TEST_ASSERT_EQUAL(FaultSeverity::CRITICAL, r->severity);
    TEST_ASSERT_EQUAL(FaultConfidence::PROBABLE, r->confidence);
}

void test_fault_confirmation_recovery_and_critical_immediate_bypass() {
    FaultManager fm;
    const FaultContextSnapshot ctx = makeCtx(true);

    // Non-critical fault requires 3 consecutive observations to confirm
    fm.observeCondition(FaultCode::SENSOR_NOISE_EXCESSIVE, true, FaultSeverity::WARNING,
                        FaultConfidence::PROBABLE, FaultSource::SENSOR_MANAGER, 100U, ctx, 3U, 2U);
    fm.observeCondition(FaultCode::SENSOR_NOISE_EXCESSIVE, true, FaultSeverity::WARNING,
                        FaultConfidence::PROBABLE, FaultSource::SENSOR_MANAGER, 200U, ctx, 3U, 2U);
    TEST_ASSERT_FALSE(fm.hasActiveFault(FaultCode::SENSOR_NOISE_EXCESSIVE));

    fm.observeCondition(FaultCode::SENSOR_NOISE_EXCESSIVE, true, FaultSeverity::WARNING,
                        FaultConfidence::PROBABLE, FaultSource::SENSOR_MANAGER, 300U, ctx, 3U, 2U);
    TEST_ASSERT_TRUE(fm.hasActiveFault(FaultCode::SENSOR_NOISE_EXCESSIVE));

    // Critical fault MUST NOT be delayed by confirmation count
    fm.observeCondition(FaultCode::OVERFLOW_RISK_HIGH_LEVEL, true, FaultSeverity::CRITICAL,
                        FaultConfidence::CONFIRMED, FaultSource::FLOAT_SENSOR, 350U, ctx, 5U, 3U);
    TEST_ASSERT_TRUE(fm.hasActiveFault(FaultCode::OVERFLOW_RISK_HIGH_LEVEL));

    // Non-latched warning auto-clears after 2 recovery observations and moves to history
    fm.observeCondition(FaultCode::SENSOR_NOISE_EXCESSIVE, false, FaultSeverity::WARNING,
                        FaultConfidence::PROBABLE, FaultSource::SENSOR_MANAGER, 400U, ctx, 3U, 2U);
    TEST_ASSERT_TRUE(fm.hasActiveFault(FaultCode::SENSOR_NOISE_EXCESSIVE));
    fm.observeCondition(FaultCode::SENSOR_NOISE_EXCESSIVE, false, FaultSeverity::WARNING,
                        FaultConfidence::PROBABLE, FaultSource::SENSOR_MANAGER, 500U, ctx, 3U, 2U);
    TEST_ASSERT_FALSE(fm.hasActiveFault(FaultCode::SENSOR_NOISE_EXCESSIVE));
    TEST_ASSERT_EQUAL_UINT32(1U, fm.getHistoryCount());
    TEST_ASSERT_EQUAL(FaultCode::SENSOR_NOISE_EXCESSIVE, fm.getHistoryLatest(0U)->code);
    TEST_ASSERT_FALSE(fm.getHistoryLatest(0U)->active);
}

void test_acknowledgement_never_clears_active_fault_and_policy_cannot_weaken_critical() {
    FaultManager fm;
    const FaultContextSnapshot ctx = makeCtx(true);

    // Mandatory critical safety policy CANNOT be disabled or weakened
    TEST_ASSERT_FALSE(fm.getPolicyTable().setOverride(FaultCode::EMERGENCY_STOP_ACTIVE,
                                                      RESP_LOG_ONLY));
    TEST_ASSERT_FALSE(fm.getPolicyTable().setOverride(FaultCode::OVERFLOW_RISK_HIGH_LEVEL,
                                                      RESP_DISPLAY_WARNING));
    // Optional non-mandatory warning CAN be adjusted
    TEST_ASSERT_TRUE(fm.getPolicyTable().setOverride(FaultCode::SENSOR_NOISE_EXCESSIVE,
                                                     RESP_LOG_ONLY));

    const uint32_t id = fm.raiseFault(FaultCode::EMERGENCY_STOP_ACTIVE, FaultSeverity::CRITICAL,
                                      FaultConfidence::CONFIRMED, FaultSource::SAFETY_MANAGER,
                                      1000U, ctx);
    TEST_ASSERT_TRUE(fm.acknowledgeFault(id, 1500U, ctx));

    // Still active, still latched, still NOT recoveryEligible
    const FaultRecord* r = fm.findActiveById(id);
    TEST_ASSERT_NOT_NULL(r);
    TEST_ASSERT_TRUE(r->acknowledged);
    TEST_ASSERT_TRUE(r->active);
    TEST_ASSERT_FALSE(r->recoveryEligible);

    // Reset attempt while condition is still active MUST fail to clear it
    TEST_ASSERT_EQUAL_UINT32(0U, fm.clearEligibleFaults(true, 2000U, ctx));
    TEST_ASSERT_TRUE(fm.hasActiveLockoutFault());

    // Once condition clears, unauthorized reset is rejected; authorized reset clears & archives
    fm.markConditionCleared(FaultCode::EMERGENCY_STOP_ACTIVE, 2500U, ctx);
    TEST_ASSERT_EQUAL_UINT32(0U, fm.clearEligibleFaults(false, 2600U, ctx));
    TEST_ASSERT_EQUAL_UINT32(1U, fm.clearEligibleFaults(true, 2700U, ctx));
    TEST_ASSERT_FALSE(fm.hasActiveLockoutFault());
    TEST_ASSERT_EQUAL_UINT32(1U, fm.getHistoryCount());
}

void test_event_rate_limiting_and_auto_retry_disabled_by_default() {
    FaultManager fm;
    const FaultContextSnapshot ctx = makeCtx(true);

    TEST_ASSERT_FALSE(fm.getAutoRetryConfig().enabled);

    // Repetitive non-bypass events within rate limit window are rate-limited
    fm.logSafetyEvent(SafetyEventType::SAFETY_AUTH_DENIED, FaultCode::INSTALLATION_UNVERIFIED,
                      FaultSeverity::WARNING, FaultConfidence::CONFIRMED, 1000U, ctx, "deny",
                      false);
    fm.logSafetyEvent(SafetyEventType::SAFETY_AUTH_DENIED, FaultCode::INSTALLATION_UNVERIFIED,
                      FaultSeverity::WARNING, FaultConfidence::CONFIRMED, 2000U, ctx, "deny",
                      false);
    TEST_ASSERT_EQUAL_UINT32(1U, fm.getEventLog().count());

    // After rate limit window passes, next event is recorded
    fm.logSafetyEvent(SafetyEventType::SAFETY_AUTH_DENIED, FaultCode::INSTALLATION_UNVERIFIED,
                      FaultSeverity::WARNING, FaultConfidence::CONFIRMED, 7000U, ctx, "deny",
                      false);
    TEST_ASSERT_EQUAL_UINT32(2U, fm.getEventLog().count());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_fault_classification_severity_confidence_and_deduplication);
    RUN_TEST(test_fault_confirmation_recovery_and_critical_immediate_bypass);
    RUN_TEST(test_acknowledgement_never_clears_active_fault_and_policy_cannot_weaken_critical);
    RUN_TEST(test_event_rate_limiting_and_auto_retry_disabled_by_default);
    return UNITY_END();
}
