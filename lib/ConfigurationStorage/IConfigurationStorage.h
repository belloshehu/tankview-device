#ifndef TANKVIEW_ICONFIGURATION_STORAGE_H
#define TANKVIEW_ICONFIGURATION_STORAGE_H

#include <stdint.h>

#include "PersistedConfig.h"

namespace tankview {
namespace storage {

enum class StorageStatus : uint8_t {
    OK = 0,
    NOT_INITIALIZED,
    NOT_FOUND,
    CORRUPTED_CRC,
    UNSUPPORTED_VERSION,
    SIZE_MISMATCH,
    WRITE_FAILED,
    ERASE_FAILED
};

class IConfigurationStorage {
public:
    virtual ~IConfigurationStorage() = default;

    virtual StorageStatus init() = 0;
    virtual bool isInitialized() const = 0;
    virtual StorageStatus load(PersistedSystemConfig& outConfig) = 0;
    virtual StorageStatus save(const PersistedSystemConfig& config) = 0;
    virtual StorageStatus erase() = 0;
    virtual uint32_t getWriteCount() const = 0;
};

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_ICONFIGURATION_STORAGE_H
