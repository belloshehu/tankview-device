#ifndef TANKVIEW_BLE_PROTOCOL_H
#define TANKVIEW_BLE_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

#include "BleTypes.h"
#include "HalTypes.h"
#include "app_config.h"

namespace tankview {
namespace ble {

// Explicit wire-format constants (little-endian, NO raw C++ struct memcpy!).
// Fragment frame header (6 bytes) fits comfortably even inside default ATT MTU 23 (20 B max chunk):
//   [0] version (1)
//   [1] flags (bit 0 = first fragment, bit 1 = last fragment, bit 2 = requires indication)
//   [2] fragIndex (0..63)
//   [3] fragCount (1..64)
//   [4..5] msgId (uint16_t LE)
// Logical message header inside reassembled payload (8 bytes):
//   [0] msgType (BleMsgType)
//   [1] reserved / subCode
//   [2..3] reqId (uint16_t LE — application correlation ID)
//   [4..5] seq (uint16_t LE — monotonic sequence)
//   [6..7] bodyLen (uint16_t LE — validated against total reassembled length)

static constexpr size_t BLE_FRAG_HEADER_BYTES    = 6U;
static constexpr size_t BLE_LOGICAL_HEADER_BYTES = 8U;
static constexpr size_t BLE_ATT_OVERHEAD_BYTES   = 3U;
static constexpr uint8_t BLE_FRAG_FLAG_FIRST     = 0x01U;
static constexpr uint8_t BLE_FRAG_FLAG_LAST      = 0x02U;
static constexpr uint8_t BLE_FRAG_FLAG_INDICATE  = 0x04U;

// Explicit sentinel values for unknown / unavailable measurements (Section 15)
static constexpr int16_t  BLE_UNKNOWN_I16  = -32768;   // 0x8000 -> unknown / not applicable
static constexpr uint16_t BLE_UNKNOWN_U16  = 0xFFFFU;  // unknown / not applicable (e.g. float %)
static constexpr uint32_t BLE_UNKNOWN_U32  = 0xFFFFFFFFUL;

struct BleLogicalMessage {
    uint8_t    version;
    BleMsgType msgType;
    uint8_t    subCode;
    uint16_t   msgId;
    uint16_t   reqId;
    uint16_t   seq;
    uint16_t   bodyLen;
    uint8_t    body[app_config::BLE_MAX_MESSAGE_PAYLOAD_BYTES];
};

// Explicit little-endian byte helpers (platform/alignment independent)
class ByteWriter {
public:
    ByteWriter(uint8_t* buf, size_t cap) : buf_(buf), cap_(cap), pos_(0U), overflow_(false) {}

    bool writeU8(uint8_t v);
    bool writeU16(uint16_t v);
    bool writeI16(int16_t v);
    bool writeU32(uint32_t v);
    bool writeBytes(const uint8_t* data, size_t len);
    bool writeString(const char* str, size_t maxLen);  // 1-byte length prefix + UTF-8 bytes

    size_t length() const { return pos_; }
    bool hasOverflow() const { return overflow_; }

private:
    uint8_t* buf_;
    size_t   cap_;
    size_t   pos_;
    bool     overflow_;
};

class ByteReader {
public:
    ByteReader(const uint8_t* buf, size_t len) : buf_(buf), len_(len), pos_(0U) {}

    bool readU8(uint8_t& out);
    bool readU16(uint16_t& out);
    bool readI16(int16_t& out);
    bool readU32(uint32_t& out);
    bool readBytes(uint8_t* out, size_t count);
    bool readString(char* out, size_t outCap);  // reads 1-byte len + copies null-terminated

    size_t remaining() const { return (pos_ <= len_) ? (len_ - pos_) : 0U; }

private:
    const uint8_t* buf_;
    size_t         len_;
    size_t         pos_;
};

// Compute usable payload bytes per fragment for any negotiated ATT MTU (23..247)
size_t computeMaxFragmentChunkBytes(uint16_t attMtu);

// Encode logical message into flat buffer [8-byte logical header + body]
bool encodeLogicalMessage(const BleLogicalMessage& msg, uint8_t* outBuf, size_t outCap,
                          size_t& outLen);

// Decode flat reassembled buffer into BleLogicalMessage (strict bounds validation)
BleErrorCode decodeLogicalMessage(const uint8_t* inBuf, size_t inLen, uint8_t version,
                                  uint16_t msgId, BleLogicalMessage& outMsg);

// Fragmentation generator (stateless chunk extractor — zero heap!)
uint8_t computeFragmentCount(size_t logicalLen, uint16_t attMtu);
bool buildFragmentFrame(uint8_t version, uint16_t msgId, bool indicate, uint16_t attMtu,
                        const uint8_t* logicalBuf, size_t logicalLen, uint8_t fragIndex,
                        uint8_t* outFrame, size_t outCap, size_t& outFrameLen);

// Bounded single-message reassembly engine (zero dynamic allocation!)
class BleReassembler {
public:
    BleReassembler();

    void reset();
    void checkTimeout(hal::TimeMs nowMs);

    // Feed an incoming GATT write chunk.
    // Returns ERR_OK if accepted; sets outComplete=true when full logical message is ready.
    BleErrorCode pushFragment(const uint8_t* frame, size_t frameLen, hal::TimeMs nowMs,
                              bool& outComplete, BleLogicalMessage& outMsg);

    bool isInProgress() const { return active_; }
    uint32_t getTimeoutCount() const { return timeouts_; }
    uint32_t getErrorCount() const { return errors_; }

private:
    bool        active_;
    uint8_t     version_;
    uint16_t    msgId_;
    uint8_t     expectedCount_;
    uint8_t     receivedCount_;
    uint64_t    receivedBitmap_;
    size_t      totalBytes_;
    hal::TimeMs startedAtMs_;
    uint8_t     buffer_[BLE_LOGICAL_HEADER_BYTES + app_config::BLE_MAX_MESSAGE_PAYLOAD_BYTES];
    uint32_t    timeouts_;
    uint32_t    errors_;
};

// Build standard structured error response message
void buildErrorMessage(uint16_t reqId, uint16_t seq, BleErrorCode code, const char* detail,
                       BleLogicalMessage& outMsg);

}  // namespace ble
}  // namespace tankview

#endif  // TANKVIEW_BLE_PROTOCOL_H
