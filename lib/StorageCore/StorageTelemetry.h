#ifndef TANKVIEW_STORAGE_TELEMETRY_H
#define TANKVIEW_STORAGE_TELEMETRY_H

#include <stddef.h>
#include <stdint.h>

#include "HalTypes.h"
#include "SchemaVersions.h"
#include "StorageResult.h"
#include "TimeTypes.h"

namespace tankview {
namespace storage {

// Read-only storage telemetry snapshot (Phase 6 Section 30).
// Prepared for GLCD Storage Diagnostics and future Web Dashboard / BLE / Mobile consumers.
struct StorageTelemetrySnapshot {
    bool                  initialized;
    bool                  kvReady;
    bool                  fsMounted;
    bool                  recoveryRequired;
    bool                  corruptedRecordsRecovered;

    uint32_t              totalCapacityBytes;
    uint32_t              usedCapacityBytes;
    uint32_t              availableCapacityBytes;
    uint32_t              reservedCapacityBytes;
    uint8_t               usedCapacityPct;

    uint32_t              sessionRecordCount;
    uint32_t              waterLevelRecordCount;
    uint32_t              floatTransitionRecordCount;
    uint32_t              consumptionObsRecordCount;
    uint32_t              faultRecordCount;
    uint32_t              safetyEventRecordCount;
    uint32_t              totalHistoricalRecords;

    size_t                pendingWriteCount;
    uint32_t              droppedNonCriticalCount;
    uint32_t              retentionPruneCount;
    uint32_t              totalKvWrites;
    uint32_t              totalFsWrites;
    uint32_t              totalBytesWritten;
    hal::TimeMs           lastSuccessfulWriteMs;
    uint32_t              lastFlushDurationUs;
    StorageResult         lastError;

    StorageSchemaSnapshot schemas;
    uint32_t              configRevision;
    timesvc::TimeValidity timeValidity;
    uint32_t              cloudSyncCheckpointSeq;
};

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_STORAGE_TELEMETRY_H
