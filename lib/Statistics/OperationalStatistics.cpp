#include "OperationalStatistics.h"

#include "BinaryCodec.h"
#include "SchemaVersions.h"

namespace tankview {
namespace stats {

namespace {
constexpr uint32_t kStatsMagic = 0x54565354UL;  // "TVST"
}  // namespace

OperationalStatistics::OperationalStatistics(storage::IKeyValueStore* kv)
    : kv_(kv),
      data_{},
      completedDurationSumSec_(0ULL),
      dirty_(false),
      lastCheckpointMs_(0U),
      checkpointCount_(0U) {}

storage::StorageResult OperationalStatistics::load() {
    if (kv_ == nullptr || !kv_->isInitialized()) {
        return storage::StorageResult::NOT_INITIALIZED;
    }
    uint8_t buf[96];
    size_t len = 0U;
    const storage::StorageResult st = kv_->getBytes(kKvNamespace, kKeyStats, buf, sizeof(buf), len);
    if (st != storage::StorageResult::SUCCESS) {
        return st;
    }
    if (len < 64U) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    storage::BinaryReader crcR(buf + len - 4U, 4U);
    uint32_t storedCrc = 0U;
    crcR.getU32(storedCrc);
    if (storedCrc != storage::crc32Bytes(buf, len - 4U)) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    storage::BinaryReader r(buf, len - 4U);
    uint32_t magic = 0U;
    uint16_t sch   = 0U;
    if (!r.getU32(magic) || !r.getU16(sch) || magic != kStatsMagic) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    if (sch != storage::kSchemaStatisticsCurrent) {
        return storage::StorageResult::UNSUPPORTED_SCHEMA;
    }

    OperationalStatsSnapshot tmp{};
    uint64_t sumSec = 0ULL;
    r.getU32(tmp.totalCommandedPumpStarts);
    r.getU32(tmp.totalCompletedSessions);
    r.getU32(tmp.totalInterruptedSessions);
    r.getU32(tmp.totalAbnormalSessions);
    r.getU64(tmp.totalCommandedPumpRuntimeSec);
    r.getU32(tmp.longestCompletedSessionSec);
    r.getU32(tmp.shortestCompletedSessionSec);
    r.getU32(tmp.lastCompletedSessionSec);
    r.getU64(sumSec);
    r.getU32(tmp.sensorFailureCount);
    r.getU32(tmp.runtimeViolationCount);
    r.getU32(tmp.criticalFaultCount);
    r.getU32(tmp.unexpectedResetCount);
    r.getU32(tmp.sensorConfigChangeCount);
    if (!r.ok()) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    if (tmp.totalCompletedSessions > 0U) {
        tmp.averageCompletedSessionSec =
            static_cast<uint32_t>(sumSec / static_cast<uint64_t>(tmp.totalCompletedSessions));
    }
    data_                    = tmp;
    completedDurationSumSec_ = sumSec;
    dirty_                   = false;
    return storage::StorageResult::SUCCESS;
}

storage::StorageResult OperationalStatistics::forceCheckpoint(hal::TimeMs nowMs) {
    if (kv_ == nullptr || !kv_->isInitialized()) {
        return storage::StorageResult::NOT_INITIALIZED;
    }
    uint8_t buf[96];
    storage::BinaryWriter w(buf, sizeof(buf));
    w.putU32(kStatsMagic);
    w.putU16(storage::kSchemaStatisticsCurrent);
    w.putU32(data_.totalCommandedPumpStarts);
    w.putU32(data_.totalCompletedSessions);
    w.putU32(data_.totalInterruptedSessions);
    w.putU32(data_.totalAbnormalSessions);
    w.putU64(data_.totalCommandedPumpRuntimeSec);
    w.putU32(data_.longestCompletedSessionSec);
    w.putU32(data_.shortestCompletedSessionSec);
    w.putU32(data_.lastCompletedSessionSec);
    w.putU64(completedDurationSumSec_);
    w.putU32(data_.sensorFailureCount);
    w.putU32(data_.runtimeViolationCount);
    w.putU32(data_.criticalFaultCount);
    w.putU32(data_.unexpectedResetCount);
    w.putU32(data_.sensorConfigChangeCount);
    w.putU32(storage::crc32Bytes(buf, w.size()));
    if (!w.ok()) {
        return storage::StorageResult::INVALID_DATA;
    }
    const storage::StorageResult st = kv_->putBytes(kKvNamespace, kKeyStats, buf, w.size());
    if (st == storage::StorageResult::SUCCESS) {
        dirty_            = false;
        lastCheckpointMs_ = nowMs;
        ++checkpointCount_;
    }
    return st;
}

storage::StorageResult OperationalStatistics::checkpointIfDue(hal::TimeMs nowMs,
                                                              uint32_t intervalSec) {
    if (!dirty_) {
        return storage::StorageResult::SUCCESS;
    }
    if ((nowMs - lastCheckpointMs_) < (intervalSec * 1000UL)) {
        return storage::StorageResult::SUCCESS;
    }
    return forceCheckpoint(nowMs);
}

storage::StorageResult OperationalStatistics::reset() {
    data_                    = OperationalStatsSnapshot{};
    completedDurationSumSec_ = 0ULL;
    dirty_                   = false;
    if (kv_ != nullptr && kv_->isInitialized()) {
        return kv_->removeKey(kKvNamespace, kKeyStats);
    }
    return storage::StorageResult::SUCCESS;
}

void OperationalStatistics::recordPumpStart() {
    ++data_.totalCommandedPumpStarts;
    dirty_ = true;
}

void OperationalStatistics::recordCompletedSession(uint32_t durationSec, bool normalCompletion) {
    ++data_.totalCompletedSessions;
    if (!normalCompletion) {
        ++data_.totalAbnormalSessions;
    }
    data_.totalCommandedPumpRuntimeSec += static_cast<uint64_t>(durationSec);
    data_.lastCompletedSessionSec = durationSec;
    completedDurationSumSec_ += static_cast<uint64_t>(durationSec);

    if (durationSec > data_.longestCompletedSessionSec) {
        data_.longestCompletedSessionSec = durationSec;
    }
    if (data_.shortestCompletedSessionSec == 0U || durationSec < data_.shortestCompletedSessionSec) {
        data_.shortestCompletedSessionSec = durationSec;
    }
    data_.averageCompletedSessionSec = static_cast<uint32_t>(
        completedDurationSumSec_ / static_cast<uint64_t>(data_.totalCompletedSessions));
    dirty_ = true;
}

void OperationalStatistics::recordInterruptedSession() {
    ++data_.totalInterruptedSessions;
    ++data_.totalAbnormalSessions;
    dirty_ = true;
}

void OperationalStatistics::recordSensorFailure() {
    ++data_.sensorFailureCount;
    dirty_ = true;
}

void OperationalStatistics::recordRuntimeViolation() {
    ++data_.runtimeViolationCount;
    dirty_ = true;
}

void OperationalStatistics::recordCriticalFault() {
    ++data_.criticalFaultCount;
    dirty_ = true;
}

void OperationalStatistics::recordUnexpectedReset() {
    ++data_.unexpectedResetCount;
    dirty_ = true;
}

void OperationalStatistics::recordSensorConfigChange() {
    ++data_.sensorConfigChangeCount;
    dirty_ = true;
}

OperationalStatsSnapshot OperationalStatistics::getSnapshot(hal::TimeMs uptimeMs,
                                                            uint32_t histRecordCount) const {
    OperationalStatsSnapshot snap = data_;
    snap.currentBootUptimeMs      = uptimeMs;
    snap.historicalRecordCount    = histRecordCount;
    return snap;
}

}  // namespace stats
}  // namespace tankview
