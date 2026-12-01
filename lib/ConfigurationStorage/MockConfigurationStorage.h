#ifndef TANKVIEW_MOCK_CONFIGURATION_STORAGE_H
#define TANKVIEW_MOCK_CONFIGURATION_STORAGE_H

#include <stdint.h>
#include <string.h>

#include "IConfigurationStorage.h"

namespace tankview {
namespace storage {

// In-memory mock storage for host Unity tests (supports corruption, version mismatch, write fail).
class MockConfigurationStorage : public IConfigurationStorage {
public:
    MockConfigurationStorage()
        : initialized_(false),
          hasBlob_(false),
          failInit_(false),
          failWrites_(false),
          writeCount_(0U) {
        memset(&blob_, 0, sizeof(blob_));
    }

    StorageStatus init() override {
        if (failInit_) {
            initialized_ = false;
            return StorageStatus::WRITE_FAILED;
        }
        initialized_ = true;
        return StorageStatus::OK;
    }

    bool isInitialized() const override { return initialized_; }

    StorageStatus load(PersistedSystemConfig& outConfig) override {
        if (!initialized_) {
            return StorageStatus::NOT_INITIALIZED;
        }
        if (!hasBlob_) {
            return StorageStatus::NOT_FOUND;
        }
        if (blob_.magic != kPersistedConfigMagic) {
            return StorageStatus::CORRUPTED_CRC;
        }
        if (blob_.schemaVersion != kPersistedSchemaVersion) {
            return StorageStatus::UNSUPPORTED_VERSION;
        }
        if (blob_.crc32 != blob_.calculateCrc()) {
            return StorageStatus::CORRUPTED_CRC;
        }
        outConfig = blob_;
        return StorageStatus::OK;
    }

    StorageStatus save(const PersistedSystemConfig& config) override {
        if (!initialized_) {
            return StorageStatus::NOT_INITIALIZED;
        }
        if (failWrites_) {
            return StorageStatus::WRITE_FAILED;
        }
        PersistedSystemConfig toStore = config;
        toStore.magic                 = kPersistedConfigMagic;
        toStore.schemaVersion         = kPersistedSchemaVersion;
        toStore.updateCrc();

        // Skip redundant flash write if identical blob is already stored.
        if (hasBlob_ && memcmp(&blob_, &toStore, sizeof(PersistedSystemConfig)) == 0) {
            return StorageStatus::OK;
        }

        blob_    = toStore;
        hasBlob_ = true;
        ++writeCount_;
        return StorageStatus::OK;
    }

    StorageStatus erase() override {
        if (!initialized_) {
            return StorageStatus::NOT_INITIALIZED;
        }
        memset(&blob_, 0, sizeof(blob_));
        hasBlob_ = false;
        return StorageStatus::OK;
    }

    uint32_t getWriteCount() const override { return writeCount_; }

    // Test fault-injection helpers
    void setFailInit(bool fail) { failInit_ = fail; }
    void setFailWrites(bool fail) { failWrites_ = fail; }
    void injectCorruption() {
        if (hasBlob_) {
            blob_.crc32 ^= 0xDEADBEEFUL;
        }
    }
    void injectUnsupportedVersion(uint16_t badVersion) {
        if (hasBlob_) {
            blob_.schemaVersion = badVersion;
        }
    }
    bool hasStoredBlob() const { return hasBlob_; }

private:
    bool                  initialized_;
    bool                  hasBlob_;
    bool                  failInit_;
    bool                  failWrites_;
    uint32_t              writeCount_;
    PersistedSystemConfig blob_;
};

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_MOCK_CONFIGURATION_STORAGE_H
