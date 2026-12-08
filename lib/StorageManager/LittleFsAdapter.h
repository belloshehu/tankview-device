#ifndef TANKVIEW_LITTLEFS_ADAPTER_H
#define TANKVIEW_LITTLEFS_ADAPTER_H

#ifdef ARDUINO

#include "IFileSystem.h"
#include "app_config.h"

#include <LittleFS.h>

namespace tankview {
namespace storage {

// ESP32 LittleFS backend mounting the dedicated datafs partition.
// Safety invariant (Phase 6 Section 5 & 25): NEVER auto-formats on mount failure!
class LittleFsAdapter : public IFileSystem {
public:
    explicit LittleFsAdapter(const char* mountPoint = app_config::STORAGE_DATAFS_MOUNT_POINT,
                             const char* partitionLabel = app_config::STORAGE_DATAFS_LABEL);

    StorageResult mount() override;
    void unmount() override;
    bool isMounted() const override { return mounted_; }

    uint32_t totalBytes() const override;
    uint32_t usedBytes() const override;

    StorageResult ensureDir(const char* path) override;
    StorageResult appendBytes(const char* path, const uint8_t* data, size_t len) override;
    StorageResult writeFile(const char* path, const uint8_t* data, size_t len) override;
    StorageResult readSlice(const char* path, size_t offset, uint8_t* outBuf, size_t maxLen,
                            size_t& outRead) const override;
    StorageResult streamFile(
        const char* path, uint8_t* chunkBuf, size_t chunkCap,
        bool (*onChunk)(const uint8_t* data, size_t len, void* ctx),
        void* ctx) const override;
    StorageResult truncateFile(const char* path, size_t newSize) override;
    StorageResult removeFile(const char* path) override;
    StorageResult renameFile(const char* fromPath, const char* toPath) override;
    bool fileExists(const char* path) const override;
    size_t fileSize(const char* path) const override;

    uint32_t getWriteCount() const override { return writeCount_; }
    uint32_t getBytesWritten() const override { return bytesWritten_; }

private:
    const char*           mountPoint_;
    const char*           partitionLabel_;
    mutable fs::LittleFSFS fs_;  // Dedicated instance per partition (HW-DEF-08)
    bool                  mounted_;
    uint32_t              writeCount_;
    uint32_t              bytesWritten_;
};

}  // namespace storage
}  // namespace tankview

#endif  // ARDUINO
#endif  // TANKVIEW_LITTLEFS_ADAPTER_H
