#ifdef ARDUINO

#include "NvsConfigurationStorage.h"

#include <string.h>

namespace tankview {
namespace storage {

NvsConfigurationStorage::NvsConfigurationStorage()
    : initialized_(false), hasCachedCrc_(false), cachedCrc_(0UL), writeCount_(0U) {}

StorageStatus NvsConfigurationStorage::init() {
    if (!prefs_.begin(kNamespace, false)) {
        initialized_ = false;
        return StorageStatus::WRITE_FAILED;
    }
    initialized_ = true;
    return StorageStatus::OK;
}

StorageStatus NvsConfigurationStorage::load(PersistedSystemConfig& outConfig) {
    if (!initialized_) {
        return StorageStatus::NOT_INITIALIZED;
    }
    const size_t storedLen = prefs_.getBytesLength(kKeyBlob);
    if (storedLen == 0U) {
        return StorageStatus::NOT_FOUND;
    }
    if (storedLen != sizeof(PersistedSystemConfig)) {
        return StorageStatus::SIZE_MISMATCH;
    }

    PersistedSystemConfig tmp{};
    const size_t readLen = prefs_.getBytes(kKeyBlob, &tmp, sizeof(tmp));
    if (readLen != sizeof(tmp)) {
        return StorageStatus::CORRUPTED_CRC;
    }
    if (tmp.magic != kPersistedConfigMagic) {
        return StorageStatus::CORRUPTED_CRC;
    }
    if (tmp.schemaVersion != kPersistedSchemaVersion) {
        return StorageStatus::UNSUPPORTED_VERSION;
    }
    if (tmp.crc32 != tmp.calculateCrc()) {
        return StorageStatus::CORRUPTED_CRC;
    }

    outConfig     = tmp;
    hasCachedCrc_ = true;
    cachedCrc_    = tmp.crc32;
    return StorageStatus::OK;
}

StorageStatus NvsConfigurationStorage::save(const PersistedSystemConfig& config) {
    if (!initialized_) {
        return StorageStatus::NOT_INITIALIZED;
    }

    PersistedSystemConfig toStore = config;
    toStore.magic                 = kPersistedConfigMagic;
    toStore.schemaVersion         = kPersistedSchemaVersion;
    toStore.updateCrc();

    // Avoid unnecessary flash writes if identical configuration is already stored.
    if (hasCachedCrc_ && cachedCrc_ == toStore.crc32) {
        PersistedSystemConfig existing{};
        if (load(existing) == StorageStatus::OK &&
            memcmp(&existing, &toStore, sizeof(PersistedSystemConfig)) == 0) {
            return StorageStatus::OK;
        }
    }

    const size_t written = prefs_.putBytes(kKeyBlob, &toStore, sizeof(toStore));
    if (written != sizeof(toStore)) {
        return StorageStatus::WRITE_FAILED;
    }

    hasCachedCrc_ = true;
    cachedCrc_    = toStore.crc32;
    ++writeCount_;
    return StorageStatus::OK;
}

StorageStatus NvsConfigurationStorage::erase() {
    if (!initialized_) {
        return StorageStatus::NOT_INITIALIZED;
    }
    prefs_.remove(kKeyBlob);
    hasCachedCrc_ = false;
    cachedCrc_    = 0UL;
    return StorageStatus::OK;
}

}  // namespace storage
}  // namespace tankview

#endif  // ARDUINO
