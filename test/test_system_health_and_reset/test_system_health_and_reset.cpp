#include <unity.h>

#include "FloatSwitch/FloatSwitchSensor.h"
#include "MockBoardHal.h"
#include "MockSystemHealthProvider.h"
#include "PumpController.h"
#include "SafetyManager.h"
#include "SensorManager.h"
#include "SystemHealthMonitor.h"

using namespace tankview;
using namespace tankview::hal;
using namespace tankview::sensors;
using namespace tankview::pump;
using namespace tankview::safety;
using namespace tankview::fault;
using namespace tankview::syshealth;

void setUp() {}
void tearDown() {}

void test_brownout_unexpected_reset_applies_cooldown_and_watchdog_reset_latches_lockout() {
    MockClock                clock;
    MockGpio                 gpio;
    MockRelay                relay(true, false);
    MockWatchdog             wdt;
    MockSystemHealthProvider prov;
    SystemHealthMonitor      mon(prov, clock, &wdt);
    FloatSwitchSensor        flt(3U, gpio, clock, MeasurementSource::SIMULATED);
    SensorManager            sm(clock);
    sm.attachSensors(nullptr, nullptr, &flt);

    // 1. Brownout reset -> UNEXPECTED_RESET WARNING + 60s startup restriction (not lockout)
    wdt.init(5U);
    prov.setResetReason(SystemResetReason::BROWNOUT);
    mon.init();
    SafetyManager safeBrown(clock, sm, &mon, nullptr, nullptr, nullptr, true);
    safeBrown.init(SafetyPolicyConfig::createSimulationDefault());
    TEST_ASSERT_TRUE(safeBrown.getFaultManager().hasActiveFault(FaultCode::UNEXPECTED_RESET));
    TEST_ASSERT_EQUAL(SafetyState::RESTRICTED, safeBrown.getSafetyState());
    TEST_ASSERT_TRUE(safeBrown.getRestartRestrictionRemainingSec() > 0UL);

    // 2. Task watchdog reset -> WATCHDOG_RESET CRITICAL + LOCKOUT on boot!
    prov.setResetReason(SystemResetReason::TASK_WATCHDOG);
    mon.init();
    SafetyManager safeWdt(clock, sm, &mon, nullptr, nullptr, nullptr, true);
    safeWdt.init(SafetyPolicyConfig::createSimulationDefault());
    TEST_ASSERT_TRUE(safeWdt.getFaultManager().hasActiveFault(FaultCode::WATCHDOG_RESET));
    TEST_ASSERT_EQUAL(SafetyState::LOCKOUT, safeWdt.getSafetyState());
    TEST_ASSERT_TRUE(safeWdt.isLockoutActive());
}

void test_missed_loop_deadline_low_heap_and_watchdog_feeding_discipline() {
    MockClock                clock;
    MockGpio                 gpio;
    MockWatchdog             wdt;
    MockSystemHealthProvider prov;
    SystemHealthMonitor      mon(prov, clock, &wdt);
    FloatSwitchSensor        flt(3U, gpio, clock, MeasurementSource::SIMULATED);
    SensorManager            sm(clock);
    sm.attachSensors(nullptr, nullptr, &flt);

    wdt.init(5U);
    prov.setResetReason(SystemResetReason::POWER_ON);
    SystemHealthThresholds th = SystemHealthThresholds::createDefault();
    th.maxLoopBudgetUs               = 20000UL;  // 20 ms
    th.maxConsecutiveMissedDeadlines = 3U;
    mon.init(th);

    SafetyManager safe(clock, sm, &mon, nullptr, nullptr, nullptr, true);
    safe.init(SafetyPolicyConfig::createSimulationDefault());

    // Normal loop (5 ms) feeds watchdog cleanly
    mon.beginLoop();
    clock.advanceMs(5U);
    mon.endLoop();
    TEST_ASSERT_TRUE(mon.feedWatchdogIfHealthy());
    TEST_ASSERT_EQUAL_UINT32(1U, wdt.getFeedCount());

    // 3 consecutive missed deadlines (30 ms each) -> loopDeadlineFault + stops feeding WDT!
    for (int i = 0; i < 3; ++i) {
        mon.beginLoop();
        clock.advanceMs(30U);
        mon.endLoop();
    }
    TEST_ASSERT_TRUE(mon.hasLoopDeadlineFault());
    TEST_ASSERT_FALSE(mon.feedWatchdogIfHealthy());
    TEST_ASSERT_EQUAL_UINT32(1U, wdt.getFeedCount());

    // SafetyManager escalates loop deadline + critical low heap into LOCKOUT
    prov.setFreeHeapBytes(16000UL);
    mon.sampleSystemMetrics();
    SafetyEvaluationInput in{};
    in.configValid             = true;
    in.configuredMaxRuntimeSec = 1800UL;
    safe.evaluate(in);
    TEST_ASSERT_TRUE(safe.getFaultManager().hasActiveFault(FaultCode::LOOP_DEADLINE_EXCEEDED));
    TEST_ASSERT_TRUE(safe.getFaultManager().hasActiveFault(FaultCode::LOW_HEAP_CRITICAL));
    TEST_ASSERT_EQUAL(SafetyState::LOCKOUT, safe.getSafetyState());
}

void test_configuration_corruption_and_storage_failure_faulting() {
    MockClock                clock;
    MockSystemHealthProvider prov;
    SystemHealthMonitor      mon(prov, clock, nullptr);
    SensorManager            sm(clock);
    mon.init();

    SafetyManager safe(clock, sm, &mon, nullptr, nullptr, nullptr, true);
    safe.init(SafetyPolicyConfig::createSimulationDefault());

    safe.reportConfigurationCorruption(2U);
    TEST_ASSERT_TRUE(safe.getFaultManager().hasActiveFault(FaultCode::CONFIG_CORRUPTED));
    TEST_ASSERT_EQUAL(SafetyState::LOCKOUT, safe.getSafetyState());

    safe.reportStorageFailure(2U);
    TEST_ASSERT_TRUE(safe.getFaultManager().hasActiveFault(FaultCode::STORAGE_FAILURE));
    TEST_ASSERT_EQUAL_UINT32(1U, mon.getSnapshot().storageErrorCount);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_brownout_unexpected_reset_applies_cooldown_and_watchdog_reset_latches_lockout);
    RUN_TEST(test_missed_loop_deadline_low_heap_and_watchdog_feeding_discipline);
    RUN_TEST(test_configuration_corruption_and_storage_failure_faulting);
    return UNITY_END();
}
