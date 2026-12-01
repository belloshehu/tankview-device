#ifndef TANKVIEW_OPERATIONAL_STATISTICS_H
#define TANKVIEW_OPERATIONAL_STATISTICS_H

#include <stdint.h>

#include "HalTypes.h"
#include "IKeyValueStore.h"
#include "StorageResult.h"
#include "app_config.h"

namespace tankview {
namespace stats {

// Lifetime & rolling operational counters (Phase 6 Section 18).
// Explicitly distinguishes commanded runtime from verified physical runtime.
struct OperationalStatsSnapshot {
    uint32_t    totalCommandedPumpStarts;
    uint32_t    totalCompletedSessions;
    uint32_t    totalInterruptedSessions;
    uint32_t    totalAbnormalSessions;
    uint64_t    totalCommandedPumpRuntimeSec;

    uint32_t    longestCompletedSessionSec;
    uint32_t    shortestCompletedSessionSec;
    uint32_t    averageCompletedSessionSec;
    uint32_t    lastCompletedSessionSec;

    uint32_t    sensorFailureCount;
    uint32_t    runtimeViolationCount;
    uint32_t    criticalFaultCount;
    uint32_t    unexpectedResetCount;
    uint32_t    sensorConfigChangeCount;

    hal::TimeMs currentBootUptimeMs;
    uint32_t    historicalRecordCount;
};

// Flash-wear-aware statistics manager: updates in RAM and checkpoints periodically to NVS.
class OperationalStatistics {
public:
    static constexpr const char* kKvNamespace = "tv_stat";
    static constexpr const char* kKeyStats    = "op_stats_v1";

    explicit OperationalStatistics(storage::IKeyValueStore* kv = nullptr);

    storage::StorageResult load();
    storage::StorageResult checkpointIfDue(hal::TimeMs nowMs,
                                           uint32_t intervalSec = app_config::STORAGE_STATS_CHECKPOINT_SEC);
    storage::StorageResult forceCheckpoint(hal::TimeMs nowMs);
    storage::StorageResult reset();

    void recordPumpStart();
    void recordCompletedSession(uint32_t durationSec, bool normalCompletion);
    void recordInterruptedSession();
    void recordSensorFailure();
    void recordRuntimeViolation();
    void recordCriticalFault();
    void recordUnexpectedReset();
    void recordSensorConfigChange();

    OperationalStatsSnapshot getSnapshot(hal::TimeMs uptimeMs, uint32_t histRecordCount) const;
    bool isDirty() const { return dirty_; }
    uint32_t getCheckpointCount() const { return checkpointCount_; }

private:
    storage::IKeyValueStore* kv_;
    OperationalStatsSnapshot data_;
    uint64_t                 completedDurationSumSec_;
    bool                     dirty_;
    hal::TimeMs              lastCheckpointMs_;
    uint32_t                 checkpointCount_;
};

}  // namespace stats
}  // namespace tankview

#endif  // TANKVIEW_OPERATIONAL_STATISTICS_H
