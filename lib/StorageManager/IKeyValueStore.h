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

    virtual uint32_t getWriteCount() const = 0;
    virtual uint32_t getBytesWritten() const = 0;
};

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_IKEY_VALUE_STORE_H
