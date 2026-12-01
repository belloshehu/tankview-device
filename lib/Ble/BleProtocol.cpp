#include "BleProtocol.h"

#include <string.h>

namespace tankview {
namespace ble {

bool ByteWriter::writeU8(uint8_t v) {
    if (pos_ + 1U > cap_) {
        overflow_ = true;
        return false;
    }
    buf_[pos_++] = v;
    return true;
}

bool ByteWriter::writeU16(uint16_t v) {
    if (pos_ + 2U > cap_) {
        overflow_ = true;
        return false;
    }
    buf_[pos_++] = static_cast<uint8_t>(v & 0xFFU);
    buf_[pos_++] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
    return true;
}

bool ByteWriter::writeI16(int16_t v) {
    return writeU16(static_cast<uint16_t>(v));
}

bool ByteWriter::writeU32(uint32_t v) {
    if (pos_ + 4U > cap_) {
        overflow_ = true;
        return false;
    }
    buf_[pos_++] = static_cast<uint8_t>(v & 0xFFUL);
    buf_[pos_++] = static_cast<uint8_t>((v >> 8U) & 0xFFUL);
    buf_[pos_++] = static_cast<uint8_t>((v >> 16U) & 0xFFUL);
    buf_[pos_++] = static_cast<uint8_t>((v >> 24U) & 0xFFUL);
    return true;
}

bool ByteWriter::writeBytes(const uint8_t* data, size_t len) {
    if (len == 0U) {
        return true;
    }
    if (!data || pos_ + len > cap_) {
        overflow_ = true;
        return false;
    }
    memcpy(buf_ + pos_, data, len);
    pos_ += len;
    return true;
}

bool ByteWriter::writeString(const char* str, size_t maxLen) {
    size_t len = (str != nullptr) ? strlen(str) : 0U;
    if (len > maxLen) {
        len = maxLen;
    }
    if (len > 255U) {
        len = 255U;
    }
    if (!writeU8(static_cast<uint8_t>(len))) {
        return false;
    }
    return writeBytes(reinterpret_cast<const uint8_t*>(str), len);
}

bool ByteReader::readU8(uint8_t& out) {
    if (pos_ + 1U > len_) {
        return false;
    }
    out = buf_[pos_++];
    return true;
}

bool ByteReader::readU16(uint16_t& out) {
    if (pos_ + 2U > len_) {
        return false;
    }
    out = static_cast<uint16_t>(buf_[pos_]) |
          static_cast<uint16_t>(static_cast<uint16_t>(buf_[pos_ + 1U]) << 8U);
    pos_ += 2U;
    return true;
}

bool ByteReader::readI16(int16_t& out) {
    uint16_t raw = 0U;
    if (!readU16(raw)) {
        return false;
    }
    out = static_cast<int16_t>(raw);
    return true;
}

bool ByteReader::readU32(uint32_t& out) {
    if (pos_ + 4U > len_) {
        return false;
    }
    out = static_cast<uint32_t>(buf_[pos_]) |
          (static_cast<uint32_t>(buf_[pos_ + 1U]) << 8U) |
          (static_cast<uint32_t>(buf_[pos_ + 2U]) << 16U) |
          (static_cast<uint32_t>(buf_[pos_ + 3U]) << 24U);
    pos_ += 4U;
    return true;
}

bool ByteReader::readBytes(uint8_t* out, size_t count) {
    if (count == 0U) {
        return true;
    }
    if (!out || pos_ + count > len_) {
        return false;
    }
    memcpy(out, buf_ + pos_, count);
    pos_ += count;
    return true;
}

bool ByteReader::readString(char* out, size_t outCap) {
    if (!out || outCap == 0U) {
        return false;
    }
    uint8_t len = 0U;
    if (!readU8(len)) {
        return false;
    }
    if (pos_ + len > len_) {
        return false;
    }
    const size_t copyLen = (static_cast<size_t>(len) < (outCap - 1U)) ? len : (outCap - 1U);
    if (copyLen > 0U) {
        memcpy(out, buf_ + pos_, copyLen);
    }
    out[copyLen] = '\0';
    pos_ += len;
    return true;
}

size_t computeMaxFragmentChunkBytes(uint16_t attMtu) {
    uint16_t effectiveMtu = attMtu;
    if (effectiveMtu < app_config::BLE_DEFAULT_ATT_MTU) {
        effectiveMtu = app_config::BLE_DEFAULT_ATT_MTU;
    }
    if (effectiveMtu > app_config::BLE_PREFERRED_ATT_MTU) {
        effectiveMtu = app_config::BLE_PREFERRED_ATT_MTU;
    }
    const size_t attPayload = static_cast<size_t>(effectiveMtu) - BLE_ATT_OVERHEAD_BYTES;
    if (attPayload <= BLE_FRAG_HEADER_BYTES) {
        return 1U;
    }
    return attPayload - BLE_FRAG_HEADER_BYTES;
}

bool encodeLogicalMessage(const BleLogicalMessage& msg, uint8_t* outBuf, size_t outCap,
                          size_t& outLen) {
    outLen = 0U;
    if (!outBuf || msg.bodyLen > app_config::BLE_MAX_MESSAGE_PAYLOAD_BYTES) {
        return false;
    }
    ByteWriter w(outBuf, outCap);
    w.writeU8(static_cast<uint8_t>(msg.msgType));
    w.writeU8(msg.subCode);
    w.writeU16(msg.reqId);
    w.writeU16(msg.seq);
    w.writeU16(msg.bodyLen);
    w.writeBytes(msg.body, msg.bodyLen);
    if (w.hasOverflow()) {
        return false;
    }
    outLen = w.length();
    return true;
}

BleErrorCode decodeLogicalMessage(const uint8_t* inBuf, size_t inLen, uint8_t version,
                                  uint16_t msgId, BleLogicalMessage& outMsg) {
    memset(&outMsg, 0, sizeof(outMsg));
    if (version != app_config::BLE_PROTOCOL_VERSION) {
        return BleErrorCode::ERR_UNSUPPORTED_VERSION;
    }
    if (!inBuf || inLen < BLE_LOGICAL_HEADER_BYTES) {
        return BleErrorCode::ERR_MALFORMED_FRAME;
    }
    ByteReader r(inBuf, inLen);
    uint8_t typeRaw = 0U;
    if (!r.readU8(typeRaw) || !r.readU8(outMsg.subCode) || !r.readU16(outMsg.reqId) ||
        !r.readU16(outMsg.seq) || !r.readU16(outMsg.bodyLen)) {
        return BleErrorCode::ERR_MALFORMED_FRAME;
    }
    if (outMsg.bodyLen > app_config::BLE_MAX_MESSAGE_PAYLOAD_BYTES) {
        return BleErrorCode::ERR_OVERSIZED_PAYLOAD;
    }
    if (r.remaining() != outMsg.bodyLen) {
        return BleErrorCode::ERR_MALFORMED_FRAME;
    }
    outMsg.version = version;
    outMsg.msgType = static_cast<BleMsgType>(typeRaw);
    outMsg.msgId   = msgId;
    if (outMsg.bodyLen > 0U && !r.readBytes(outMsg.body, outMsg.bodyLen)) {
        return BleErrorCode::ERR_MALFORMED_FRAME;
    }
    return BleErrorCode::ERR_OK;
}

uint8_t computeFragmentCount(size_t logicalLen, uint16_t attMtu) {
    if (logicalLen == 0U) {
        return 0U;
    }
    const size_t chunk = computeMaxFragmentChunkBytes(attMtu);
    const size_t count = (logicalLen + chunk - 1U) / chunk;
    if (count > app_config::BLE_MAX_FRAGMENTS_PER_MSG) {
        return 0U;
    }
    return static_cast<uint8_t>(count);
}

bool buildFragmentFrame(uint8_t version, uint16_t msgId, bool indicate, uint16_t attMtu,
                        const uint8_t* logicalBuf, size_t logicalLen, uint8_t fragIndex,
                        uint8_t* outFrame, size_t outCap, size_t& outFrameLen) {
    outFrameLen = 0U;
    const uint8_t fragCount = computeFragmentCount(logicalLen, attMtu);
    if (!logicalBuf || !outFrame || fragCount == 0U || fragIndex >= fragCount) {
        return false;
    }
    const size_t chunkMax = computeMaxFragmentChunkBytes(attMtu);
    const size_t offset   = static_cast<size_t>(fragIndex) * chunkMax;
    if (offset >= logicalLen) {
        return false;
    }
    size_t copyLen = logicalLen - offset;
    if (copyLen > chunkMax) {
        copyLen = chunkMax;
    }
    uint8_t flags = 0U;
    if (fragIndex == 0U) {
        flags |= BLE_FRAG_FLAG_FIRST;
    }
    if (fragIndex + 1U == fragCount) {
        flags |= BLE_FRAG_FLAG_LAST;
    }
    if (indicate) {
        flags |= BLE_FRAG_FLAG_INDICATE;
    }
    ByteWriter w(outFrame, outCap);
    w.writeU8(version);
    w.writeU8(flags);
    w.writeU8(fragIndex);
    w.writeU8(fragCount);
    w.writeU16(msgId);
    w.writeBytes(logicalBuf + offset, copyLen);
    if (w.hasOverflow()) {
        return false;
    }
    outFrameLen = w.length();
    return true;
}

BleReassembler::BleReassembler()
    : active_(false),
      version_(0U),
      msgId_(0U),
      expectedCount_(0U),
      receivedCount_(0U),
      receivedBitmap_(0ULL),
      totalBytes_(0U),
      startedAtMs_(0U),
      timeouts_(0U),
      errors_(0U) {
    memset(buffer_, 0, sizeof(buffer_));
}

void BleReassembler::reset() {
    active_         = false;
    version_        = 0U;
    msgId_          = 0U;
    expectedCount_  = 0U;
    receivedCount_  = 0U;
    receivedBitmap_ = 0ULL;
    totalBytes_     = 0U;
    startedAtMs_    = 0U;
}

void BleReassembler::checkTimeout(hal::TimeMs nowMs) {
    if (active_ && (nowMs - startedAtMs_) >= app_config::BLE_REASSEMBLY_TIMEOUT_MS) {
        ++timeouts_;
        reset();
    }
}

BleErrorCode BleReassembler::pushFragment(const uint8_t* frame, size_t frameLen, hal::TimeMs nowMs,
                                          bool& outComplete, BleLogicalMessage& outMsg) {
    outComplete = false;
    checkTimeout(nowMs);

    if (!frame || frameLen <= BLE_FRAG_HEADER_BYTES) {
        ++errors_;
        return BleErrorCode::ERR_MALFORMED_FRAME;
    }

    ByteReader r(frame, frameLen);
    uint8_t  version   = 0U;
    uint8_t  flags     = 0U;
    uint8_t  fragIndex = 0U;
    uint8_t  fragCount = 0U;
    uint16_t msgId     = 0U;
    if (!r.readU8(version) || !r.readU8(flags) || !r.readU8(fragIndex) || !r.readU8(fragCount) ||
        !r.readU16(msgId)) {
        ++errors_;
        return BleErrorCode::ERR_MALFORMED_FRAME;
    }

    if (version != app_config::BLE_PROTOCOL_VERSION) {
        ++errors_;
        return BleErrorCode::ERR_UNSUPPORTED_VERSION;
    }
    if (fragCount == 0U || fragCount > app_config::BLE_MAX_FRAGMENTS_PER_MSG ||
        fragIndex >= fragCount) {
        ++errors_;
        return BleErrorCode::ERR_BAD_FRAGMENT;
    }

    const size_t chunkLen = r.remaining();
    if (chunkLen == 0U) {
        ++errors_;
        return BleErrorCode::ERR_BAD_FRAGMENT;
    }

    // Starting a new logical message requires fragment 0 with FIRST flag
    if (!active_) {
        if (fragIndex != 0U || (flags & BLE_FRAG_FLAG_FIRST) == 0U) {
            ++errors_;
            return BleErrorCode::ERR_BAD_FRAGMENT;
        }
        active_         = true;
        version_        = version;
        msgId_          = msgId;
        expectedCount_  = fragCount;
        receivedCount_  = 0U;
        receivedBitmap_ = 0ULL;
        totalBytes_     = 0U;
        startedAtMs_    = nowMs;
    } else {
        // Strict sequential validation prevents interleaving / spoofing / duplicate corruption
        if (msgId != msgId_ || fragCount != expectedCount_ || version != version_) {
            ++errors_;
            reset();
            return BleErrorCode::ERR_BAD_FRAGMENT;
        }
        if (fragIndex != receivedCount_) {
            ++errors_;
            reset();
            return BleErrorCode::ERR_BAD_FRAGMENT;
        }
    }

    const uint64_t bit = (1ULL << fragIndex);
    if ((receivedBitmap_ & bit) != 0ULL) {
        ++errors_;
        reset();
        return BleErrorCode::ERR_BAD_FRAGMENT;
    }
    if (totalBytes_ + chunkLen > sizeof(buffer_)) {
        ++errors_;
        reset();
        return BleErrorCode::ERR_OVERSIZED_PAYLOAD;
    }

    if (!r.readBytes(buffer_ + totalBytes_, chunkLen)) {
        ++errors_;
        reset();
        return BleErrorCode::ERR_MALFORMED_FRAME;
    }

    totalBytes_ += chunkLen;
    receivedBitmap_ |= bit;
    ++receivedCount_;

    if (receivedCount_ == expectedCount_) {
        if ((flags & BLE_FRAG_FLAG_LAST) == 0U) {
            ++errors_;
            reset();
            return BleErrorCode::ERR_BAD_FRAGMENT;
        }
        const BleErrorCode rc = decodeLogicalMessage(buffer_, totalBytes_, version_, msgId_, outMsg);
        reset();
        if (rc != BleErrorCode::ERR_OK) {
            ++errors_;
            return rc;
        }
        outComplete = true;
    }
    return BleErrorCode::ERR_OK;
}

void buildErrorMessage(uint16_t reqId, uint16_t seq, BleErrorCode code, const char* detail,
                       BleLogicalMessage& outMsg) {
    memset(&outMsg, 0, sizeof(outMsg));
    outMsg.version = app_config::BLE_PROTOCOL_VERSION;
    outMsg.msgType = BleMsgType::MSG_ERROR_RSP;
    outMsg.subCode = static_cast<uint8_t>(code);
    outMsg.reqId   = reqId;
    outMsg.seq     = seq;
    ByteWriter w(outMsg.body, sizeof(outMsg.body));
    w.writeU8(static_cast<uint8_t>(code));
    w.writeString(detail ? detail : bleErrorCodeToStr(code), 64U);
    outMsg.bodyLen = static_cast<uint16_t>(w.length());
}

}  // namespace ble
}  // namespace tankview
