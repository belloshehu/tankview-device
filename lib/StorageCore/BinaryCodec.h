#ifndef TANKVIEW_BINARY_CODEC_H
#define TANKVIEW_BINARY_CODEC_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace tankview {
namespace storage {

// IEEE 802.3 CRC32 (portable integrity check — NOT a cryptographic authentication mechanism).
inline uint32_t crc32Bytes(const uint8_t* data, size_t length) {
    uint32_t crc = 0xFFFFFFFFUL;
    for (size_t i = 0U; i < length; ++i) {
        crc ^= static_cast<uint32_t>(data[i]);
        for (uint8_t bit = 0U; bit < 8U; ++bit) {
            if ((crc & 1UL) != 0UL) {
                crc = (crc >> 1U) ^ 0xEDB88320UL;
            } else {
                crc >>= 1U;
            }
        }
    }
    return ~crc;
}

// Explicit little-endian bounds-checked binary writer.
// Eliminates raw C++ struct padding, alignment, and endianness hazards on flash.
class BinaryWriter {
public:
    BinaryWriter(uint8_t* buf, size_t capacity)
        : buf_(buf), cap_(capacity), pos_(0U), overflow_(false) {}

    bool ok() const { return !overflow_; }
    size_t size() const { return pos_; }
    size_t remaining() const { return (pos_ <= cap_) ? (cap_ - pos_) : 0U; }

    bool putU8(uint8_t v) {
        if (pos_ + 1U > cap_) {
            overflow_ = true;
            return false;
        }
        buf_[pos_++] = v;
        return true;
    }

    bool putBool(bool v) { return putU8(v ? 1U : 0U); }

    bool putU16(uint16_t v) {
        if (pos_ + 2U > cap_) {
            overflow_ = true;
            return false;
        }
        buf_[pos_++] = static_cast<uint8_t>(v & 0xFFU);
        buf_[pos_++] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
        return true;
    }

    bool putU32(uint32_t v) {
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

    bool putI32(int32_t v) { return putU32(static_cast<uint32_t>(v)); }

    bool putU64(uint64_t v) {
        if (pos_ + 8U > cap_) {
            overflow_ = true;
            return false;
        }
        for (uint8_t i = 0U; i < 8U; ++i) {
            buf_[pos_++] = static_cast<uint8_t>((v >> (8U * i)) & 0xFFULL);
        }
        return true;
    }

    bool putF32(float v) {
        uint32_t bits = 0UL;
        memcpy(&bits, &v, sizeof(bits));
        return putU32(bits);
    }

    bool putBytes(const uint8_t* src, size_t len) {
        if (len == 0U) {
            return true;
        }
        if (src == nullptr || pos_ + len > cap_) {
            overflow_ = true;
            return false;
        }
        memcpy(buf_ + pos_, src, len);
        pos_ += len;
        return true;
    }

private:
    uint8_t* buf_;
    size_t   cap_;
    size_t   pos_;
    bool     overflow_;
};

// Explicit little-endian bounds-checked binary reader.
class BinaryReader {
public:
    BinaryReader(const uint8_t* buf, size_t length)
        : buf_(buf), len_(length), pos_(0U), underflow_(false) {}

    bool ok() const { return !underflow_; }
    size_t position() const { return pos_; }
    size_t remaining() const { return (pos_ <= len_) ? (len_ - pos_) : 0U; }

    bool getU8(uint8_t& out) {
        if (pos_ + 1U > len_) {
            underflow_ = true;
            return false;
        }
        out = buf_[pos_++];
        return true;
    }

    bool getBool(bool& out) {
        uint8_t v = 0U;
        if (!getU8(v)) {
            return false;
        }
        out = (v != 0U);
        return true;
    }

    bool getU16(uint16_t& out) {
        if (pos_ + 2U > len_) {
            underflow_ = true;
            return false;
        }
        out = static_cast<uint16_t>(buf_[pos_]) |
              (static_cast<uint16_t>(buf_[pos_ + 1U]) << 8U);
        pos_ += 2U;
        return true;
    }

    bool getU32(uint32_t& out) {
        if (pos_ + 4U > len_) {
            underflow_ = true;
            return false;
        }
        out = static_cast<uint32_t>(buf_[pos_]) |
              (static_cast<uint32_t>(buf_[pos_ + 1U]) << 8U) |
              (static_cast<uint32_t>(buf_[pos_ + 2U]) << 16U) |
              (static_cast<uint32_t>(buf_[pos_ + 3U]) << 24U);
        pos_ += 4U;
        return true;
    }

    bool getI32(int32_t& out) {
        uint32_t u = 0UL;
        if (!getU32(u)) {
            return false;
        }
        out = static_cast<int32_t>(u);
        return true;
    }

    bool getU64(uint64_t& out) {
        if (pos_ + 8U > len_) {
            underflow_ = true;
            return false;
        }
        out = 0ULL;
        for (uint8_t i = 0U; i < 8U; ++i) {
            out |= (static_cast<uint64_t>(buf_[pos_ + i]) << (8U * i));
        }
        pos_ += 8U;
        return true;
    }

    bool getF32(float& out) {
        uint32_t bits = 0UL;
        if (!getU32(bits)) {
            return false;
        }
        memcpy(&out, &bits, sizeof(out));
        return true;
    }

    bool getBytes(uint8_t* dst, size_t len) {
        if (len == 0U) {
            return true;
        }
        if (dst == nullptr || pos_ + len > len_) {
            underflow_ = true;
            return false;
        }
        memcpy(dst, buf_ + pos_, len);
        pos_ += len;
        return true;
    }

private:
    const uint8_t* buf_;
    size_t         len_;
    size_t         pos_;
    bool           underflow_;
};

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_BINARY_CODEC_H
