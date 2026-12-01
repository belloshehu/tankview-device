#ifndef TANKVIEW_HISTORICAL_RECORD_H
#define TANKVIEW_HISTORICAL_RECORD_H

#include <stddef.h>
#include <stdint.h>

#include "DataQuality.h"
#include "HalTypes.h"
#include "StorageResult.h"
#include "TimeTypes.h"
#include "app_config.h"

namespace tankview {
namespace storage {

constexpr uint32_t kHistFrameMagic = 0x54564852UL;  // "TVHR"
constexpr size_t   kHistHeaderSize = 44U;           // Fixed portable binary header size
constexpr size_t   kHistFooterSize = 4U;            // Trailing IEEE 802.3 CRC32

enum class HistoricalRecordType : uint8_t {
    NONE = 0,
    PUMP_SESSION = 1,
    WATER_LEVEL = 2,
    FLOAT_TRANSITION = 3,
    CONSUMPTION_OBSERVATION = 4,
    FAULT_RECORD = 5,
    SAFETY_EVENT = 6,
    AGGREGATE_SUMMARY = 7
};

inline const char* historicalRecordTypeToStr(HistoricalRecordType t) {
    switch (t) {
        case HistoricalRecordType::PUMP_SESSION:
            return "PUMP_SESSION";
        case HistoricalRecordType::WATER_LEVEL:
            return "WATER_LEVEL";
        case HistoricalRecordType::FLOAT_TRANSITION:
            return "FLOAT_TRANSITION";
        case HistoricalRecordType::CONSUMPTION_OBSERVATION:
            return "CONSUMPTION_OBS";
        case HistoricalRecordType::FAULT_RECORD:
            return "FAULT_RECORD";
        case HistoricalRecordType::SAFETY_EVENT:
            return "SAFETY_EVENT";
        case HistoricalRecordType::AGGREGATE_SUMMARY:
            return "AGGREGATE";
        default:
            return "NONE";
    }
}

// Compact, versioned, endianness-safe historical record envelope (Phase 6 Section 9 & 28).
// Prepared for future local dashboard JSON export & idempotent cloud synchronization.
struct HistoricalRecordEnvelope {
    uint32_t              recordId;
    uint32_t              sequenceNumber;
    HistoricalRecordType  recordType;
    uint16_t              schemaVersion;
    uint32_t              bootId;
    hal::TimeMs           monotonicMs;
    uint64_t              wallClockEpochSec;
    timesvc::TimeValidity timeValidity;
    uint32_t              configRevision;
    uint32_t              calibrationRevision;
    DataQuality           dataQuality;
    bool                  syncEligible;
    uint16_t              payloadLength;
    uint8_t               payload[app_config::STORAGE_MAX_RECORD_PAYLOAD];

    size_t encodedFrameSize() const {
        return kHistHeaderSize + static_cast<size_t>(payloadLength) + kHistFooterSize;
    }

    // Encode to fixed little-endian binary frame with trailing CRC32
    StorageResult encodeFrame(uint8_t* outBuf, size_t maxLen, size_t& outLen) const;

    // Decode & validate magic, length, and CRC32 from binary buffer
    static StorageResult decodeFrame(const uint8_t* buf, size_t bufLen,
                                     HistoricalRecordEnvelope& outEnv, size_t& outConsumedBytes);

    // Format compact JSON metadata summary for future web dashboard & cloud export
    size_t toJsonSummary(char* outBuf, size_t maxLen) const;
};

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_HISTORICAL_RECORD_H
