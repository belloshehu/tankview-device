#include "TaskDiagnostics.h"

#include <string.h>

namespace tankview {
namespace tasks {

TaskDiagnosticsTracker::TaskDiagnosticsTracker() {
    reset();
}

void TaskDiagnosticsTracker::reset() {
    memset(&snap_, 0, sizeof(snap_));
    snap_.cpuUtilizationSupported = false;  // Never fabricate CPU % when runtime stats unavailable
    for (uint8_t i = 0U; i < static_cast<uint8_t>(TaskId::COUNT); ++i) {
        const TaskSpec& sp           = getTaskSpec(static_cast<TaskId>(i));
        snap_.tasks[i].id            = sp.id;
        snap_.tasks[i].coreAffinity  = sp.coreAffinity;
        snap_.tasks[i].priority      = sp.priority;
        snap_.tasks[i].stackAllocatedBytes = sp.stackBytes;
    }
}

void TaskDiagnosticsTracker::markTaskRunning(TaskId id, bool running) {
    const uint8_t idx = static_cast<uint8_t>(id);
    if (idx < static_cast<uint8_t>(TaskId::COUNT)) {
        snap_.tasks[idx].running = running;
    }
}

void TaskDiagnosticsTracker::recordIteration(TaskId id, uint32_t execDurationUs, uint32_t jitterUs,
                                             uint32_t stackHighWaterFreeBytes, bool fedWatchdog) {
    const uint8_t idx = static_cast<uint8_t>(id);
    if (idx >= static_cast<uint8_t>(TaskId::COUNT)) {
        return;
    }
    const TaskSpec& sp  = getTaskSpec(id);
    TaskRuntimeMetrics& m = snap_.tasks[idx];
    ++m.runCount;
    m.lastExecDurationUs      = execDurationUs;
    m.stackHighWaterFreeBytes = stackHighWaterFreeBytes;
    if (execDurationUs > m.maxExecDurationUs) {
        m.maxExecDurationUs = execDurationUs;
    }
    if (jitterUs > m.maxPeriodJitterUs) {
        m.maxPeriodJitterUs = jitterUs;
    }
    if (execDurationUs > sp.maxExecBudgetUs) {
        ++m.missedDeadlines;
    }
    if (fedWatchdog) {
        ++m.watchdogFeeds;
    }
}

void TaskDiagnosticsTracker::setMulticoreStatus(bool active, bool fallback) {
    snap_.multicoreActive         = active;
    snap_.taskInitFailureFallback = fallback;
}

void TaskDiagnosticsTracker::setMinFreeHeap(uint32_t minFreeHeap) {
    snap_.minFreeHeapBytes = minFreeHeap;
}

void TaskDiagnosticsTracker::setQueueStats(uint32_t storDepth, uint32_t storOvfl,
                                           uint32_t recDepth, uint32_t recOvfl,
                                           uint32_t staleRej, uint32_t uiDepth, uint32_t uiOvfl,
                                           uint32_t lockTimeouts) {
    snap_.storageQueueDepth            = storDepth;
    snap_.storageQueueOverflows        = storOvfl;
    snap_.recommendationQueueDepth     = recDepth;
    snap_.recommendationQueueOverflows = recOvfl;
    snap_.staleRecommendationsRejected = staleRej;
    snap_.uiActionQueueDepth           = uiDepth;
    snap_.uiActionQueueOverflows       = uiOvfl;
    snap_.lockTimeoutCount             = lockTimeouts;
}

void TaskDiagnosticsTracker::setEmergencyShutdownLatencyUs(uint32_t latencyUs) {
    snap_.lastEmergencyShutdownLatencyUs = latencyUs;
}

}  // namespace tasks
}  // namespace tankview
