#ifndef TANKVIEW_HISTORICAL_LOG_FILE_H
#define TANKVIEW_HISTORICAL_LOG_FILE_H

#include <stddef.h>
#include <stdint.h>

#include "HistoricalRecord.h"
#include "IFileSystem.h"
#include "StorageResult.h"
#include "app_config.h"

namespace tankview {
namespace storage {

using RecordVisitorFn = bool (*)(const HistoricalRecordEnvelope& env, void* userCtx);

struct LogRecoveryStats {
    uint32_t validRecords;
    uint32_t corruptedRecordsSkipped;
    uint32_t truncatedBytesRepaired;
    bool     corruptionDetected;
};

// Bounded rotating framed binary log store over IFileSystem.
// - Writes append-only CRC32-framed records across rotating segments (seg_0..seg_N-1).
// - Recovers valid records and truncates only damaged/partial trailing writes without wiping history.
// - Streams records with bounded stack buffers (never loads entire database into RAM).
class HistoricalLogFile {
public:
    HistoricalLogFile(IFileSystem& fs, const char* dirPath, const char* prefix,
                      uint32_t maxSegmentBytes = app_config::STORAGE_SEGMENT_MAX_BYTES,
                      uint8_t maxSegments = app_config::STORAGE_SEGMENTS_PER_CATEGORY);

    void configureLimits(uint32_t maxSegmentBytes, uint8_t maxSegments) {
        maxSegmentBytes_ = (maxSegmentBytes < 512U) ? 512U : maxSegmentBytes;
        maxSegments_     = (maxSegments < 1U) ? 1U : maxSegments;
    }

    StorageResult initAndRecover(LogRecoveryStats& outStats);
    StorageResult append(const HistoricalRecordEnvelope& env);

    // Bounded streaming iteration (oldest -> newest) across all segments.
    // Visitor returns true to continue, false to stop early (pagination).
    StorageResult iterateAll(RecordVisitorFn visitor, void* userCtx,
                             size_t& outVisitedCount) const;

    // Bounded pagination from newest (offsetFromNewest = 0 is most recent record).
    StorageResult readPageFromNewest(size_t offsetFromNewest, size_t maxRecords,
                                     HistoricalRecordEnvelope* outRecords, size_t& outCount) const;

    // Drop oldest rotated segment to reclaim space under retention pressure.
    StorageResult pruneOldestSegment();
    StorageResult clearAll();

    uint32_t getValidRecordCount() const { return validRecordCount_; }
    uint32_t getTotalBytesUsed() const;
    uint8_t getRotationCount() const { return rotationCount_; }
    void formatSegmentPath(uint8_t segIdx, char* outBuf, size_t maxLen) const;

private:
    StorageResult rotateSegments();
    StorageResult scanSegment(const char* path, bool repairTail, RecordVisitorFn visitor,
                              void* userCtx, LogRecoveryStats& stats) const;

    IFileSystem& fs_;
    const char*  dirPath_;
    const char*  prefix_;
    uint32_t     maxSegmentBytes_;
    uint8_t      maxSegments_;
    uint32_t     validRecordCount_;
    uint8_t      rotationCount_;
};

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_HISTORICAL_LOG_FILE_H
