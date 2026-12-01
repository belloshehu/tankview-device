#ifndef TANKVIEW_STORAGE_RETENTION_H
#define TANKVIEW_STORAGE_RETENTION_H

#include <stdint.h>

#include "app_config.h"

namespace tankview {
namespace storage {

// Configurable retention & write scheduling policy (Phase 6 Section 22 & 23).
// Preserves priority order:
//   1. Safety-critical metadata (NVS)         5. Completed pumping sessions
//   2. Current config & calibrations (NVS)    6. Aggregated stats & float transitions
//   3. Interrupted session marker (NVS)       7. Detailed water-level observations (pruned first)
//   4. Important fault records
struct StorageRetentionPolicy {
    uint8_t  maxFsUsagePct;            // Default 75% of datafs
    uint32_t reservedBytes;            // Reserved for metadata/models (and web if shared)
    uint32_t maxSegmentBytes;          // Per-segment rotation cap
    uint8_t  maxSegmentsPerCategory;
    uint32_t flushIntervalSec;         // Non-critical RAM queue batch flush interval
    uint32_t statsCheckpointIntervalSec;
    uint32_t periodicLevelIntervalSec;
    float    significantLevelDeltaPct;

    static StorageRetentionPolicy createDefault() {
        return {app_config::STORAGE_MAX_FS_USAGE_PCT,
                app_config::STORAGE_RESERVED_META_BYTES + app_config::STORAGE_RESERVED_WEB_BYTES,
                app_config::STORAGE_SEGMENT_MAX_BYTES,
                app_config::STORAGE_SEGMENTS_PER_CATEGORY,
                app_config::STORAGE_DEFAULT_FLUSH_SEC,
                app_config::STORAGE_STATS_CHECKPOINT_SEC,
                app_config::STORAGE_LEVEL_PERIODIC_SEC,
                app_config::STORAGE_LEVEL_DELTA_PCT};
    }
};

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_STORAGE_RETENTION_H
