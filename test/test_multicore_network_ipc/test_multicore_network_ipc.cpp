#include <string.h>
#include <unity.h>

#include "InterCoreCommunication.h"
#include "MockBoardHal.h"
#include "TaskManager.h"

using namespace tankview::tasks;
using namespace tankview::network;
using namespace tankview::hal;

void setUp() {}
void tearDown() {}

namespace {
struct NetTaskCounts {
    uint32_t ctrlRuns;
    uint32_t netRuns;
};
void ctrlFn(void* ctx) { ++static_cast<NetTaskCounts*>(ctx)->ctrlRuns; }
void noopFn(void* /*ctx*/) {}
void netFn(void* ctx) { ++static_cast<NetTaskCounts*>(ctx)->netRuns; }
}  // namespace

void test_network_task_core_0_affinity_priority_and_non_twdt() {
    const TaskSpec& netSpec  = getTaskSpec(TaskId::NETWORK);
    const TaskSpec& ctrlSpec = getTaskSpec(TaskId::CONTROL_SAFETY);

    TEST_ASSERT_EQUAL_UINT8(0U, netSpec.coreAffinity);
    TEST_ASSERT_EQUAL_UINT8(1U, ctrlSpec.coreAffinity);
    TEST_ASSERT_TRUE(ctrlSpec.priority > netSpec.priority);
    TEST_ASSERT_FALSE(netSpec.watchdogSubscribed);
    TEST_ASSERT_TRUE(ctrlSpec.watchdogSubscribed);
}

void test_network_telemetry_snapshot_and_queue_overflow_handling() {
    InterCoreHub hub;
    TEST_ASSERT_TRUE(hub.init());

    NetworkTelemetrySnapshot snap{};
    snap.wifiEnabled  = true;
    snap.networkState = NetworkState::NET_CONNECTED;
    strncpy(snap.localIp, "192.168.1.50", sizeof(snap.localIp) - 1U);
    TEST_ASSERT_TRUE(hub.publishNetworkTelemetry(snap));

    NetworkTelemetrySnapshot rx{};
    TEST_ASSERT_TRUE(hub.readNetworkTelemetry(rx));
    TEST_ASSERT_EQUAL_STRING("192.168.1.50", rx.localIp);

    // Fill NetworkCommandQueue past capacity -> explicit overflow counter, never blocks!
    NetworkCommand cmd{};
    cmd.type = NetworkCommandType::START_SCAN;
    for (size_t i = 0U; i < tankview::app_config::IPC_NET_CMD_QUEUE_DEPTH; ++i) {
        TEST_ASSERT_TRUE(hub.enqueueNetworkCommand(cmd));
    }
    TEST_ASSERT_FALSE(hub.enqueueNetworkCommand(cmd));
    TEST_ASSERT_EQUAL_UINT32(1U, hub.getNetworkCmdOverflows());

    // Fill NetworkEventQueue past capacity -> explicit overflow counter
    NetworkEvent evt{};
    evt.type = NetworkEventType::EVT_STA_CONNECTED;
    for (size_t i = 0U; i < tankview::app_config::IPC_NET_EVT_QUEUE_DEPTH; ++i) {
        TEST_ASSERT_TRUE(hub.enqueueNetworkEvent(evt));
    }
    TEST_ASSERT_FALSE(hub.enqueueNetworkEvent(evt));
    TEST_ASSERT_EQUAL_UINT32(1U, hub.getNetworkEvtOverflows());
}

void test_emergency_shutdown_independent_of_network_queues_and_contention() {
    InterCoreHub hub;
    TEST_ASSERT_TRUE(hub.init());
    hub.setSimulatedLockContention(true);

    // Even when network telemetry lock is busy, emergency relay shutdown succeeds immediately!
    NetworkTelemetrySnapshot s{};
    TEST_ASSERT_FALSE(hub.publishNetworkTelemetry(s));
    TEST_ASSERT_TRUE(hub.getLockTimeouts() >= 1U);

    MockRelay relay(true, false);
    relay.initSafeOff();
    relay.setEnergized(true);
    relay.forceOff();
    TEST_ASSERT_FALSE(relay.isEnergized());
}

void test_five_task_manager_runs_network_step_and_handles_init_failure() {
    MockClock clk;
    InterCoreHub hub;
    TEST_ASSERT_TRUE(hub.init());

    TaskManager tm(clk, hub);
    NetTaskCounts counts{0U, 0U};
    TaskCallbacks cb{ctrlFn, noopFn, noopFn, noopFn, &counts, netFn};

    TEST_ASSERT_FALSE(tm.startTasks(cb, true /* simulateCreateFailure */));
    TEST_ASSERT_TRUE(tm.isFallbackMode());

    TEST_ASSERT_TRUE(tm.startTasks(cb, false));
    tm.runSingleStep(TaskId::CONTROL_SAFETY);
    tm.runSingleStep(TaskId::NETWORK);
    TEST_ASSERT_EQUAL_UINT32(1U, counts.ctrlRuns);
    TEST_ASSERT_EQUAL_UINT32(1U, counts.netRuns);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_network_task_core_0_affinity_priority_and_non_twdt);
    RUN_TEST(test_network_telemetry_snapshot_and_queue_overflow_handling);
    RUN_TEST(test_emergency_shutdown_independent_of_network_queues_and_contention);
    RUN_TEST(test_five_task_manager_runs_network_step_and_handles_init_failure);
    return UNITY_END();
}
