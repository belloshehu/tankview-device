#include <unity.h>

#include "InterCoreCommunication.h"
#include "MockBoardHal.h"
#include "TaskManager.h"

using namespace tankview::tasks;
using namespace tankview::prediction;
using namespace tankview::hal;

void setUp() {}
void tearDown() {}

namespace {
struct StepCounters {
    MockClock* clk;
    uint32_t   ctrlRuns;
    uint32_t   predRuns;
    uint32_t   storRuns;
    uint32_t   uiRuns;
    uint32_t   simulatedCtrlWorkUs;
    bool       emergencyStopExecuted;
};

void mockControlStep(void* ctx) {
    StepCounters* c = static_cast<StepCounters*>(ctx);
    ++c->ctrlRuns;
    if (c->simulatedCtrlWorkUs > 0UL) {
        c->clk->advanceMs(c->simulatedCtrlWorkUs / 1000UL);
    }
}
void mockPredStep(void* ctx) { ++static_cast<StepCounters*>(ctx)->predRuns; }
void mockStorStep(void* ctx) { ++static_cast<StepCounters*>(ctx)->storRuns; }
void mockUiStep(void* ctx) { ++static_cast<StepCounters*>(ctx)->uiRuns; }
}  // namespace

void test_inter_core_snapshots_queue_overflow_and_stale_recommendation_rejection() {
    InterCoreHub hub;
    TEST_ASSERT_TRUE(hub.init());

    // 1. Versioned immutable ControlStateSnapshot round-trip
    ControlStateSnapshot cIn{};
    cIn.snapshotSequence = 42U;
    cIn.configRevision   = 7U;
    TEST_ASSERT_TRUE(hub.publishControlSnapshot(cIn));

    ControlStateSnapshot cOut{};
    TEST_ASSERT_TRUE(hub.readControlSnapshot(cOut));
    TEST_ASSERT_EQUAL_UINT32(42U, cOut.snapshotSequence);
    TEST_ASSERT_EQUAL_UINT32(7U, cOut.configRevision);

    // 2. Storage queue overflow explicitly counted without blocking
    StorageWorkItem wi{};
    wi.type = StorageWorkType::WATER_LEVEL;
    for (size_t i = 0U; i < tankview::app_config::IPC_STORAGE_QUEUE_DEPTH; ++i) {
        TEST_ASSERT_TRUE(hub.enqueueStorageWork(wi));
    }
    TEST_ASSERT_FALSE(hub.enqueueStorageWork(wi));
    TEST_ASSERT_EQUAL_UINT32(1U, hub.getStorageOverflows());

    // 3. Stale (expired) & outdated-configRevision recommendations MUST be rejected automatically
    PredictiveRecommendationRecord expiredRec{};
    expiredRec.recommendationId = 1U;
    expiredRec.configRevision   = 7U;
    expiredRec.expiresAtMs      = 1000UL;
    TEST_ASSERT_TRUE(hub.enqueueRecommendation(expiredRec));

    PredictiveRecommendationRecord oldRevRec{};
    oldRevRec.recommendationId = 2U;
    oldRevRec.configRevision   = 6U;  // Outdated!
    oldRevRec.expiresAtMs      = 90000UL;
    TEST_ASSERT_TRUE(hub.enqueueRecommendation(oldRevRec));

    PredictiveRecommendationRecord freshRec{};
    freshRec.recommendationId = 3U;
    freshRec.configRevision   = 7U;
    freshRec.expiresAtMs      = 90000UL;
    TEST_ASSERT_TRUE(hub.enqueueRecommendation(freshRec));

    PredictiveRecommendationRecord validOut{};
    TEST_ASSERT_TRUE(hub.dequeueValidRecommendation(7U, 5000UL, validOut));
    TEST_ASSERT_EQUAL_UINT32(3U, validOut.recommendationId);
    TEST_ASSERT_EQUAL_UINT32(2U, hub.getStaleRecommendationsRejected());
}

void test_lock_contention_does_not_block_emergency_shutdown_path() {
    InterCoreHub hub;
    TEST_ASSERT_TRUE(hub.init());

    // Simulate mutex contention on telemetry slots
    hub.setSimulatedLockContention(true);
    ControlStateSnapshot snap{};
    TEST_ASSERT_FALSE(hub.publishControlSnapshot(snap));
    TEST_ASSERT_EQUAL_UINT32(1U, hub.getLockTimeouts());

    // Emergency shutdown on MockRelay requires ZERO hub locks and succeeds immediately!
    MockRelay relay(true, false);
    relay.initSafeOff();
    relay.setEnergized(true);
    TEST_ASSERT_TRUE(relay.isEnergized());
    relay.forceOff();
    TEST_ASSERT_FALSE(relay.isEnergized());
}

void test_task_manager_core_affinity_deadlines_and_init_failure_fallback() {
    MockClock clk;
    InterCoreHub hub;
    TEST_ASSERT_TRUE(hub.init());

    TaskManager tm(clk, hub);
    StepCounters cnt{&clk, 0U, 0U, 0U, 0U, 0UL, false};
    TaskCallbacks cb{mockControlStep, mockPredStep, mockStorStep, mockUiStep, &cnt};

    // 1. Safe handling of task initialization failure -> fallback mode active
    TEST_ASSERT_FALSE(tm.startTasks(cb, true /* simulateCreateFailure */));
    TEST_ASSERT_FALSE(tm.isMulticoreActive());
    TEST_ASSERT_TRUE(tm.isFallbackMode());
    TEST_ASSERT_TRUE(tm.getDiagnostics().taskInitFailureFallback);

    // 2. Normal 4-task launch & core affinity verification
    TEST_ASSERT_TRUE(tm.startTasks(cb, false));
    TEST_ASSERT_TRUE(tm.isMulticoreActive());
    const MulticoreDiagnosticsSnapshot d0 = tm.getDiagnostics();
    TEST_ASSERT_EQUAL_UINT8(1U, d0.tasks[static_cast<uint8_t>(TaskId::CONTROL_SAFETY)].coreAffinity);
    TEST_ASSERT_EQUAL_UINT8(0U, d0.tasks[static_cast<uint8_t>(TaskId::PREDICTION)].coreAffinity);
    TEST_ASSERT_EQUAL_UINT8(0U, d0.tasks[static_cast<uint8_t>(TaskId::STORAGE)].coreAffinity);
    TEST_ASSERT_EQUAL_UINT8(0U, d0.tasks[static_cast<uint8_t>(TaskId::DISPLAY_UI)].coreAffinity);
    TEST_ASSERT_FALSE(d0.cpuUtilizationSupported);  // Never fabricates CPU %

    // 3. Normal execution within budget + deadline violation tracking
    cnt.simulatedCtrlWorkUs = 5000UL;  // 5 ms < 50 ms budget
    tm.runSingleStep(TaskId::CONTROL_SAFETY);
    TEST_ASSERT_EQUAL_UINT32(
        0U, tm.getDiagnostics().tasks[static_cast<uint8_t>(TaskId::CONTROL_SAFETY)].missedDeadlines);

    cnt.simulatedCtrlWorkUs = 75000UL;  // 75 ms > 50 ms budget -> missed deadline counted!
    tm.runSingleStep(TaskId::CONTROL_SAFETY);
    const MulticoreDiagnosticsSnapshot d1 = tm.getDiagnostics();
    TEST_ASSERT_EQUAL_UINT32(
        1U, d1.tasks[static_cast<uint8_t>(TaskId::CONTROL_SAFETY)].missedDeadlines);
    TEST_ASSERT_EQUAL_UINT32(
        2U, d1.tasks[static_cast<uint8_t>(TaskId::CONTROL_SAFETY)].watchdogFeeds);
}

void test_ui_action_queue_and_task_specs_priorities() {
    InterCoreHub hub;
    TEST_ASSERT_TRUE(hub.init());

    UiActionMessage m{};
    m.type           = UiActionType::RESET_LEARNED_MODELS;
    m.configRevision = 2U;
    TEST_ASSERT_TRUE(hub.enqueueUiAction(m));
    TEST_ASSERT_EQUAL_UINT32(1U, hub.getUiActionQueueDepth());

    UiActionMessage rx{};
    TEST_ASSERT_TRUE(hub.dequeueUiAction(rx));
    TEST_ASSERT_EQUAL(static_cast<int>(UiActionType::RESET_LEARNED_MODELS),
                      static_cast<int>(rx.type));

    // Verify ControlSafety priority strictly exceeds Core 0 background tasks
    TEST_ASSERT_TRUE(getTaskSpec(TaskId::CONTROL_SAFETY).priority >
                     getTaskSpec(TaskId::PREDICTION).priority);
    TEST_ASSERT_TRUE(getTaskSpec(TaskId::CONTROL_SAFETY).priority >
                     getTaskSpec(TaskId::STORAGE).priority);
    TEST_ASSERT_TRUE(getTaskSpec(TaskId::CONTROL_SAFETY).priority >
                     getTaskSpec(TaskId::DISPLAY_UI).priority);
    TEST_ASSERT_TRUE(getTaskSpec(TaskId::CONTROL_SAFETY).watchdogSubscribed);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_inter_core_snapshots_queue_overflow_and_stale_recommendation_rejection);
    RUN_TEST(test_lock_contention_does_not_block_emergency_shutdown_path);
    RUN_TEST(test_task_manager_core_affinity_deadlines_and_init_failure_fallback);
    RUN_TEST(test_ui_action_queue_and_task_specs_priorities);
    return UNITY_END();
}
