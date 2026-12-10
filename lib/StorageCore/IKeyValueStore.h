#ifndef TANKVIEW_IKEY_VALUE_STORE_H
#define TANKVIEW_IKEY_VALUE_STORE_H

#include <stddef.h>
#include <stdint.h>

#include "StorageResult.h"

namespace tankview {
namespace storage {

// Abstract NVS / key-value store for small configuration, calibration, safety metadata, and counters.
// Do NOT store large historical datasets in NVS.
class IKeyValueStore {
public:
    virtual ~IKeyValueStore() = default;

    virtual StorageResult init() = 0;
    virtual bool isInitialized() const = 0;

    virtual StorageResult getBytes(const char* ns, const char* key, uint8_t* outBuf,
                                   size_t maxLen, size_t& outLen) = 0;
    virtual StorageResult putBytes(const char* ns, const char* key, const uint8_t* data,
                                   size_t len) = 0;
    virtual StorageResult removeKey(const char* ns, const char* key) = 0;
    virtual bool hasKey(const char* ns, const char* key) = 0;

    // Portable little-endian uint32 convenience helpers built atop getBytes/putBytes.
    bool getUInt32(const char* ns, const char* key, uint32_t& outVal) {
        uint8_t b[4] = {0, 0, 0, 0};
        size_t  len  = 0U;
        if (getBytes(ns, key, b, sizeof(b), len) != StorageResult::SUCCESS || len != 4U) {
            return false;
        }
        outVal = static_cast<uint32_t>(b[0]) | (static_cast<uint32_t>(b[1]) << 8U) |
                 (static_cast<uint32_t>(b[2]) << 16U) | (static_cast<uint32_t>(b[3]) << 24U);
        return true;
    }

    StorageResult putUInt32(const char* ns, const char* key, uint32_t val) {
        const uint8_t b[4] = {
            static_cast<uint8_t>(val & 0xFFU),
            static_cast<uint8_t>((val >> 8U) & 0xFFU),
            static_cast<uint8_t>((val >> 16U) & 0xFFU),
            static_cast<uint8_t>((val >> 24U) & 0xFFU),
        };
        return putBytes(ns, key, b, sizeof(b));
    }

    virtual uint32_t getWriteCount() const = 0;
    virtual uint32_t getBytesWritten() const = 0;
};

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_IKEY_VALUE_STORE_H
