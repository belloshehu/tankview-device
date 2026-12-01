#ifndef TANKVIEW_TASK_DIAGNOSTICS_H
#define TANKVIEW_TASK_DIAGNOSTICS_H

#include <stdint.h>

#include "TaskConfiguration.h"

namespace tankview {
namespace tasks {

struct TaskRuntimeMetrics {
    TaskId   id;
    uint8_t  coreAffinity;
    uint8_t  priority;
    bool     running;
    uint32_t stackAllocatedBytes;
    uint32_t stackHighWaterFreeBytes;  // Remaining unused stack headroom (uxTaskGetStackHighWaterMark)
    uint32_t runCount;
    uint32_t lastExecDurationUs;
    uint32_t maxExecDurationUs;
    uint32_t maxPeriodJitterUs;
    uint32_t missedDeadlines;
    uint32_t watchdogFeeds;
};

struct MulticoreDiagnosticsSnapshot {
    bool               multicoreActive;
    bool               taskInitFailureFallback;
    uint32_t           minFreeHeapBytes;
    uint32_t           storageQueueDepth;
    uint32_t           storageQueueOverflows;
    uint32_t           recommendationQueueDepth;
    uint32_t           recommendationQueueOverflows;
    uint32_t           staleRecommendationsRejected;
    uint32_t           uiActionQueueDepth;
    uint32_t           uiActionQueueOverflows;
    uint32_t           lockTimeoutCount;
    uint32_t           lastEmergencyShutdownLatencyUs;
    bool               cpuUtilizationSupported;  // False unless FreeRTOS runtime stats enabled
    TaskRuntimeMetrics tasks[static_cast<uint8_t>(TaskId::COUNT)];
};

class TaskDiagnosticsTracker {
public:
    TaskDiagnosticsTracker();

    void reset();
    void markTaskRunning(TaskId id, bool running);
    void recordIteration(TaskId id, uint32_t execDurationUs, uint32_t jitterUs,
                         uint32_t stackHighWaterFreeBytes, bool fedWatchdog);
    void setMulticoreStatus(bool active, bool fallback);
    void setMinFreeHeap(uint32_t minFreeHeap);
    void setQueueStats(uint32_t storDepth, uint32_t storOvfl, uint32_t recDepth, uint32_t recOvfl,
                       uint32_t staleRej, uint32_t uiDepth, uint32_t uiOvfl, uint32_t lockTimeouts);
    void setEmergencyShutdownLatencyUs(uint32_t latencyUs);

    MulticoreDiagnosticsSnapshot getSnapshot() const { return snap_; }

private:
    MulticoreDiagnosticsSnapshot snap_;
};

}  // namespace tasks
}  // namespace tankview

#endif  // TANKVIEW_TASK_DIAGNOSTICS_H
