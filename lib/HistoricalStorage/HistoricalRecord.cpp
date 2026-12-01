#include "HistoricalRecord.h"

#include <stdio.h>

#include "BinaryCodec.h"

namespace tankview {
namespace storage {

StorageResult HistoricalRecordEnvelope::encodeFrame(uint8_t* outBuf, size_t maxLen,
                                                    size_t& outLen) const {
    outLen = 0U;
    if (payloadLength > app_config::STORAGE_MAX_RECORD_PAYLOAD) {
        return StorageResult::INVALID_DATA;
    }
    const size_t total = encodedFrameSize();
    if (outBuf == nullptr || maxLen < total) {
        return StorageResult::INVALID_DATA;
    }

    BinaryWriter w(outBuf, maxLen);
    w.putU32(kHistFrameMagic);
    w.putU32(recordId);
    w.putU32(sequenceNumber);
    w.putU8(static_cast<uint8_t>(recordType));
    w.putU16(schemaVersion);
    w.putU32(bootId);
    w.putU32(monotonicMs);
    w.putU64(wallClockEpochSec);
    w.putU8(static_cast<uint8_t>(timeValidity));
    w.putU32(configRevision);
    w.putU32(calibrationRevision);
    w.putU8(static_cast<uint8_t>(dataQuality));
    w.putBool(syncEligible);
    w.putU16(payloadLength);
    // Header must always be exactly kHistHeaderSize (44 bytes)
    if (w.size() != kHistHeaderSize) {
        return StorageResult::INVALID_DATA;
    }
    if (payloadLength > 0U) {
        w.putBytes(payload, payloadLength);
    }
    const uint32_t crc = crc32Bytes(outBuf, w.size());
    w.putU32(crc);
    if (!w.ok()) {
        return StorageResult::INVALID_DATA;
    }
    outLen = w.size();
    return StorageResult::SUCCESS;
}

StorageResult HistoricalRecordEnvelope::decodeFrame(const uint8_t* buf, size_t bufLen,
                                                    HistoricalRecordEnvelope& outEnv,
                                                    size_t& outConsumedBytes) {
    outConsumedBytes = 0U;
    if (buf == nullptr || bufLen < kHistHeaderSize + kHistFooterSize) {
        return StorageResult::CORRUPTED_RECORD;
    }

    BinaryReader r(buf, bufLen);
    uint32_t magic = 0U;
    uint8_t rtU8 = 0U, tvU8 = 0U, dqU8 = 0U;
    HistoricalRecordEnvelope env{};

    r.getU32(magic);
    if (magic != kHistFrameMagic) {
        return StorageResult::CORRUPTED_RECORD;
    }
    r.getU32(env.recordId);
    r.getU32(env.sequenceNumber);
    r.getU8(rtU8);
    r.getU16(env.schemaVersion);
    r.getU32(env.bootId);
    r.getU32(env.monotonicMs);
    r.getU64(env.wallClockEpochSec);
    r.getU8(tvU8);
    r.getU32(env.configRevision);
    r.getU32(env.calibrationRevision);
    r.getU8(dqU8);
    r.getBool(env.syncEligible);
    r.getU16(env.payloadLength);

    if (!r.ok() || env.payloadLength > app_config::STORAGE_MAX_RECORD_PAYLOAD) {
        return StorageResult::CORRUPTED_RECORD;
    }

    const size_t expectedFrame = kHistHeaderSize + env.payloadLength + kHistFooterSize;
    if (bufLen < expectedFrame) {
        return StorageResult::CORRUPTED_RECORD;  // Truncated frame (e.g. sudden power loss)
    }

    if (env.payloadLength > 0U) {
        r.getBytes(env.payload, env.payloadLength);
    }
    uint32_t storedCrc = 0U;
    r.getU32(storedCrc);
    if (!r.ok()) {
        return StorageResult::CORRUPTED_RECORD;
    }

    const uint32_t calcCrc = crc32Bytes(buf, kHistHeaderSize + env.payloadLength);
    if (storedCrc != calcCrc) {
        return StorageResult::CORRUPTED_RECORD;
    }

    env.recordType   = static_cast<HistoricalRecordType>(rtU8);
    env.timeValidity = static_cast<timesvc::TimeValidity>(tvU8);
    env.dataQuality  = static_cast<DataQuality>(dqU8);
    outEnv           = env;
    outConsumedBytes = expectedFrame;
    return StorageResult::SUCCESS;
}

size_t HistoricalRecordEnvelope::toJsonSummary(char* outBuf, size_t maxLen) const {
    if (outBuf == nullptr || maxLen == 0U) {
        return 0U;
    }
    const int n = snprintf(
        outBuf, maxLen,
        "{\"id\":%lu,\"seq\":%lu,\"type\":\"%s\",\"v\":%u,\"boot\":%lu,\"mono\":%lu,"
        "\"epoch\":%llu,\"tval\":\"%s\",\"cfg\":%lu,\"cal\":%lu,\"qual\":\"%s\",\"sync\":%s}",
        static_cast<unsigned long>(recordId), static_cast<unsigned long>(sequenceNumber),
        historicalRecordTypeToStr(recordType), static_cast<unsigned>(schemaVersion),
        static_cast<unsigned long>(bootId), static_cast<unsigned long>(monotonicMs),
        static_cast<unsigned long long>(wallClockEpochSec),
        timesvc::timeValidityToStr(timeValidity), static_cast<unsigned long>(configRevision),
        static_cast<unsigned long>(calibrationRevision), dataQualityToStr(dataQuality),
        syncEligible ? "true" : "false");
    return (n > 0) ? static_cast<size_t>(n) : 0U;
}

}  // namespace storage
}  // namespace tankview
