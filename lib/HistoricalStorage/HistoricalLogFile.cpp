#include "HistoricalLogFile.h"

#include <stdio.h>
#include <string.h>

#ifdef ARDUINO
#include <esp_task_wdt.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif

namespace tankview {
namespace storage {

HistoricalLogFile::HistoricalLogFile(IFileSystem& fs, const char* dirPath, const char* prefix,
                                     uint32_t maxSegmentBytes, uint8_t maxSegments)
    : fs_(fs),
      dirPath_(dirPath),
      prefix_(prefix),
      maxSegmentBytes_(maxSegmentBytes),
      maxSegments_(maxSegments == 0U ? 1U : (maxSegments > 4U ? 4U : maxSegments)),
      validRecordCount_(0U),
      rotationCount_(0U) {}

void HistoricalLogFile::formatSegmentPath(uint8_t segIdx, char* outBuf, size_t maxLen) const {
    // seg_0 is always the active newest segment; seg_1..seg_(N-1) are older rotated archives.
    snprintf(outBuf, maxLen, "%s/%s_%u.bin", dirPath_, prefix_, static_cast<unsigned>(segIdx));
}

StorageResult HistoricalLogFile::scanSegment(const char* path, bool repairTail,
                                             RecordVisitorFn visitor, void* userCtx,
                                             LogRecoveryStats& stats) const {
    if (!fs_.fileExists(path)) {
        return StorageResult::SUCCESS;
    }
    const size_t totalSz = fs_.fileSize(path);
    size_t offset        = 0U;
    size_t lastGoodEnd   = 0U;
    uint8_t frameBuf[app_config::STORAGE_MAX_FRAME_BYTES];
    uint32_t iter = 0UL;

    while (offset < totalSz) {
#ifdef ARDUINO
        if ((++iter & 15UL) == 0UL) {
            if (esp_task_wdt_status(nullptr) == ESP_OK) {
                (void)esp_task_wdt_reset();
            }
            vTaskDelay(1);
        }
#else
        (void)iter;
#endif
        size_t bytesRead       = 0U;
        const StorageResult st = fs_.readSlice(path, offset, frameBuf, sizeof(frameBuf), bytesRead);
        if (st != StorageResult::SUCCESS || bytesRead == 0U) {
            return StorageResult::READ_FAILED;
        }

        HistoricalRecordEnvelope env{};
        size_t consumed         = 0U;
        const StorageResult dec = HistoricalRecordEnvelope::decodeFrame(frameBuf, bytesRead, env,
                                                                        consumed);
        if (dec == StorageResult::SUCCESS && consumed > 0U) {
            ++stats.validRecords;
            offset += consumed;
            lastGoodEnd = offset;
            if (visitor != nullptr && !visitor(env, userCtx)) {
                return StorageResult::SUCCESS;
            }
        } else {
            // Corrupted or truncated record! Try resyncing to next kHistFrameMagic inside file;
            // if none exists, this is a truncated partial tail append -> repair cleanly!
            stats.corruptionDetected = true;
            ++stats.corruptedRecordsSkipped;

            size_t nextMagicOffset = 0U;
            bool foundNext         = false;
            for (size_t probe = 1U; probe + 4U <= bytesRead; ++probe) {
                if (frameBuf[probe] == 0x52U && frameBuf[probe + 1U] == 0x48U &&
                    frameBuf[probe + 2U] == 0x56U && frameBuf[probe + 3U] == 0x54U) {
                    nextMagicOffset = probe;
                    foundNext       = true;
                    break;
                }
            }
            if (foundNext) {
                offset += nextMagicOffset;
            } else {
                // Unrecoverable trailing partial write: truncate tail if repairing
                if (repairTail && totalSz > lastGoodEnd) {
                    stats.truncatedBytesRepaired += static_cast<uint32_t>(totalSz - lastGoodEnd);
                    fs_.truncateFile(path, lastGoodEnd);
                }
                break;
            }
        }
    }
    return StorageResult::SUCCESS;
}

StorageResult HistoricalLogFile::initAndRecover(LogRecoveryStats& outStats) {
    outStats = LogRecoveryStats{};
    if (!fs_.isMounted()) {
        return StorageResult::NOT_INITIALIZED;
    }
    fs_.ensureDir("/history");
    fs_.ensureDir(dirPath_);

    char path[64];
    for (int i = static_cast<int>(maxSegments_) - 1; i >= 0; --i) {
        formatSegmentPath(static_cast<uint8_t>(i), path, sizeof(path));
        scanSegment(path, true /* repairTail */, nullptr, nullptr, outStats);
    }
    validRecordCount_ = outStats.validRecords;
    return outStats.corruptionDetected ? StorageResult::CORRUPTED_RECORD : StorageResult::SUCCESS;
}

StorageResult HistoricalLogFile::rotateSegments() {
    char older[64];
    char newer[64];

    // Drop oldest segment if at rotation limit
    formatSegmentPath(static_cast<uint8_t>(maxSegments_ - 1U), older, sizeof(older));
    if (fs_.fileExists(older)) {
        fs_.removeFile(older);
    }

    // Shift seg_(i-1) -> seg_i
    for (int i = static_cast<int>(maxSegments_) - 1; i >= 1; --i) {
        formatSegmentPath(static_cast<uint8_t>(i - 1), newer, sizeof(newer));
        formatSegmentPath(static_cast<uint8_t>(i), older, sizeof(older));
        if (fs_.fileExists(newer)) {
            fs_.renameFile(newer, older);
        }
    }
    ++rotationCount_;

    // Recount valid records accurately after rotation
    LogRecoveryStats stats{};
    for (int i = static_cast<int>(maxSegments_) - 1; i >= 0; --i) {
        formatSegmentPath(static_cast<uint8_t>(i), older, sizeof(older));
        scanSegment(older, false, nullptr, nullptr, stats);
    }
    validRecordCount_ = stats.validRecords;
    return StorageResult::SUCCESS;
}

StorageResult HistoricalLogFile::append(const HistoricalRecordEnvelope& env) {
    if (!fs_.isMounted()) {
        return StorageResult::NOT_INITIALIZED;
    }
    uint8_t frame[app_config::STORAGE_MAX_FRAME_BYTES];
    size_t frameLen         = 0U;
    const StorageResult enc = env.encodeFrame(frame, sizeof(frame), frameLen);
    if (enc != StorageResult::SUCCESS) {
        return enc;
    }

    char activePath[64];
    formatSegmentPath(0U, activePath, sizeof(activePath));
    if (fs_.fileSize(activePath) + frameLen > maxSegmentBytes_) {
        rotateSegments();
    }

    const StorageResult st = fs_.appendBytes(activePath, frame, frameLen);
    if (st == StorageResult::SUCCESS) {
        ++validRecordCount_;
    }
    return st;
}

StorageResult HistoricalLogFile::iterateAll(RecordVisitorFn visitor, void* userCtx,
                                            size_t& outVisitedCount) const {
    outVisitedCount = 0U;
    if (!fs_.isMounted()) {
        return StorageResult::NOT_INITIALIZED;
    }
    LogRecoveryStats stats{};
    char path[64];
    // Iterate oldest archive -> newest active segment
    for (int i = static_cast<int>(maxSegments_) - 1; i >= 0; --i) {
        formatSegmentPath(static_cast<uint8_t>(i), path, sizeof(path));
        const StorageResult st = scanSegment(path, false, visitor, userCtx, stats);
        if (st != StorageResult::SUCCESS) {
            return st;
        }
    }
    outVisitedCount = stats.validRecords;
    return StorageResult::SUCCESS;
}

StorageResult HistoricalLogFile::readPageFromNewest(size_t offsetFromNewest, size_t maxRecords,
                                                    HistoricalRecordEnvelope* outRecords,
                                                    size_t& outCount) const {
    outCount = 0U;
    if (!fs_.isMounted()) {
        return StorageResult::NOT_INITIALIZED;
    }
    if (outRecords == nullptr || maxRecords == 0U) {
        return StorageResult::INVALID_DATA;
    }

    // Two-pass bounded streaming (zero heap allocation, never loads full DB into RAM).
    // Pass 1: exact total valid count.
    LogRecoveryStats countStats{};
    char path[64];
    for (int i = static_cast<int>(maxSegments_) - 1; i >= 0; --i) {
        formatSegmentPath(static_cast<uint8_t>(i), path, sizeof(path));
        scanSegment(path, false, nullptr, nullptr, countStats);
    }
    const size_t total = countStats.validRecords;
    if (total == 0U || offsetFromNewest >= total) {
        return StorageResult::SUCCESS;
    }

    const size_t endExclusive = total - offsetFromNewest;
    const size_t startIdx     = (endExclusive > maxRecords) ? (endExclusive - maxRecords) : 0U;

    struct SliceCtx {
        size_t                    curIdx;
        size_t                    startIdx;
        size_t                    endExclusive;
        HistoricalRecordEnvelope* outBuf;
        size_t                    written;
    };
    SliceCtx sctx{0U, startIdx, endExclusive, outRecords, 0U};

    auto sliceVisitor = [](const HistoricalRecordEnvelope& env, void* u) -> bool {
        SliceCtx* c = static_cast<SliceCtx*>(u);
        if (c->curIdx >= c->startIdx && c->curIdx < c->endExclusive) {
            c->outBuf[c->written++] = env;
        }
        ++c->curIdx;
        return c->curIdx < c->endExclusive;
    };

    size_t visited = 0U;
    iterateAll(sliceVisitor, &sctx, visited);

    // Reverse slice in-place so index 0 is newest
    for (size_t i = 0U; i < sctx.written / 2U; ++i) {
        const HistoricalRecordEnvelope tmp = outRecords[i];
        outRecords[i]                      = outRecords[sctx.written - 1U - i];
        outRecords[sctx.written - 1U - i]  = tmp;
    }
    outCount = sctx.written;
    return StorageResult::SUCCESS;
}

StorageResult HistoricalLogFile::pruneOldestSegment() {
    if (!fs_.isMounted()) {
        return StorageResult::NOT_INITIALIZED;
    }
    char path[64];
    for (int i = static_cast<int>(maxSegments_) - 1; i >= 1; --i) {
        formatSegmentPath(static_cast<uint8_t>(i), path, sizeof(path));
        if (fs_.fileExists(path)) {
            fs_.removeFile(path);
            LogRecoveryStats stats{};
            initAndRecover(stats);
            return StorageResult::SUCCESS;
        }
    }
    // If only seg_0 exists and retention demands pruning, clear seg_0
    formatSegmentPath(0U, path, sizeof(path));
    if (fs_.fileExists(path)) {
        fs_.removeFile(path);
        validRecordCount_ = 0U;
        return StorageResult::SUCCESS;
    }
    return StorageResult::NOT_FOUND;
}

StorageResult HistoricalLogFile::clearAll() {
    if (!fs_.isMounted()) {
        return StorageResult::NOT_INITIALIZED;
    }
    char path[64];
    for (uint8_t i = 0U; i < maxSegments_; ++i) {
        formatSegmentPath(i, path, sizeof(path));
        if (fs_.fileExists(path)) {
            fs_.removeFile(path);
        }
    }
    validRecordCount_ = 0U;
    return StorageResult::SUCCESS;
}

uint32_t HistoricalLogFile::getTotalBytesUsed() const {
    if (!fs_.isMounted()) {
        return 0UL;
    }
    uint32_t sum = 0UL;
    char path[64];
    for (uint8_t i = 0U; i < maxSegments_; ++i) {
        formatSegmentPath(i, path, sizeof(path));
        sum += static_cast<uint32_t>(fs_.fileSize(path));
    }
    return sum;
}

}  // namespace storage
}  // namespace tankview
