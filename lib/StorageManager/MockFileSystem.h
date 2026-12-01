#ifndef TANKVIEW_MOCK_FILE_SYSTEM_H
#define TANKVIEW_MOCK_FILE_SYSTEM_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "IFileSystem.h"

namespace tankview {
namespace storage {

// Full-featured in-memory MockFileSystem for host Unity tests (Phase 6 Section 32).
// Supports mount failures, storage full, write/read failures, truncated appends, and corruption.
class MockFileSystem : public IFileSystem {
public:
    static constexpr size_t kMaxFiles       = 24U;
    static constexpr size_t kMaxFileBytes   = 8192U;

    explicit MockFileSystem(uint32_t capacityBytes = 524288UL /* 512 KiB datafs */)
        : capacityBytes_(capacityBytes),
          mounted_(false),
          failMount_(false),
          failWrites_(false),
          failReads_(false),
          partialWriteLimit_(0U),
          writeCount_(0U),
          bytesWritten_(0U) {
        for (size_t i = 0U; i < kMaxFiles; ++i) {
            files_[i].inUse = false;
            files_[i].size  = 0U;
        }
    }

    StorageResult mount() override {
        if (failMount_) {
            mounted_ = false;
            return StorageResult::RECOVERY_REQUIRED;
        }
        mounted_ = true;
        return StorageResult::SUCCESS;
    }

    void unmount() override { mounted_ = false; }
    bool isMounted() const override { return mounted_; }

    uint32_t totalBytes() const override { return mounted_ ? capacityBytes_ : 0UL; }

    uint32_t usedBytes() const override {
        if (!mounted_) {
            return 0UL;
        }
        uint32_t total = 0UL;
        for (size_t i = 0U; i < kMaxFiles; ++i) {
            if (files_[i].inUse) {
                total += static_cast<uint32_t>(files_[i].size);
            }
        }
        return total;
    }

    StorageResult ensureDir(const char* path) override {
        if (!mounted_) {
            return StorageResult::NOT_INITIALIZED;
        }
        return (path != nullptr && path[0] == '/') ? StorageResult::SUCCESS
                                                   : StorageResult::INVALID_DATA;
    }

    StorageResult appendBytes(const char* path, const uint8_t* data, size_t len) override {
        if (!mounted_) {
            return StorageResult::NOT_INITIALIZED;
        }
        if (failWrites_) {
            return StorageResult::WRITE_FAILED;
        }
        if (path == nullptr || data == nullptr || len == 0U) {
            return StorageResult::INVALID_DATA;
        }
        if (usedBytes() + len > capacityBytes_) {
            return StorageResult::STORAGE_FULL;
        }

        FileSlot* f = findOrCreate(path);
        if (f == nullptr) {
            return StorageResult::STORAGE_FULL;
        }
        if (f->size + len > kMaxFileBytes) {
            return StorageResult::STORAGE_FULL;
        }

        // Simulate interrupted / partially written append on sudden power loss
        if (partialWriteLimit_ > 0U && partialWriteLimit_ < len) {
            const size_t n = partialWriteLimit_;
            partialWriteLimit_ = 0U;
            memcpy(f->data + f->size, data, n);
            f->size += n;
            ++writeCount_;
            bytesWritten_ += static_cast<uint32_t>(n);
            return StorageResult::WRITE_FAILED;
        }

        memcpy(f->data + f->size, data, len);
        f->size += len;
        ++writeCount_;
        bytesWritten_ += static_cast<uint32_t>(len);
        return StorageResult::SUCCESS;
    }

    StorageResult writeFile(const char* path, const uint8_t* data, size_t len) override {
        if (!mounted_) {
            return StorageResult::NOT_INITIALIZED;
        }
        if (failWrites_) {
            return StorageResult::WRITE_FAILED;
        }
        if (path == nullptr || (len > 0U && data == nullptr) || len > kMaxFileBytes) {
            return StorageResult::INVALID_DATA;
        }
        FileSlot* f = findOrCreate(path);
        if (f == nullptr) {
            return StorageResult::STORAGE_FULL;
        }
        const uint32_t newUsed = usedBytes() - static_cast<uint32_t>(f->size) +
                                 static_cast<uint32_t>(len);
        if (newUsed > capacityBytes_) {
            return StorageResult::STORAGE_FULL;
        }
        if (len > 0U) {
            memcpy(f->data, data, len);
        }
        f->size = len;
        ++writeCount_;
        bytesWritten_ += static_cast<uint32_t>(len);
        return StorageResult::SUCCESS;
    }

    StorageResult readSlice(const char* path, size_t offset, uint8_t* outBuf, size_t maxLen,
                            size_t& outRead) const override {
        outRead = 0U;
        if (!mounted_) {
            return StorageResult::NOT_INITIALIZED;
        }
        if (failReads_) {
            return StorageResult::READ_FAILED;
        }
        const FileSlot* f = find(path);
        if (f == nullptr) {
            return StorageResult::NOT_FOUND;
        }
        if (offset >= f->size) {
            return StorageResult::SUCCESS;
        }
        const size_t avail = f->size - offset;
        const size_t n     = (avail < maxLen) ? avail : maxLen;
        memcpy(outBuf, f->data + offset, n);
        outRead = n;
        return StorageResult::SUCCESS;
    }

    StorageResult truncateFile(const char* path, size_t newSize) override {
        if (!mounted_) {
            return StorageResult::NOT_INITIALIZED;
        }
        FileSlot* f = findMutable(path);
        if (f == nullptr) {
            return StorageResult::NOT_FOUND;
        }
        if (newSize < f->size) {
            f->size = newSize;
        }
        return StorageResult::SUCCESS;
    }

    StorageResult removeFile(const char* path) override {
        if (!mounted_) {
            return StorageResult::NOT_INITIALIZED;
        }
        FileSlot* f = findMutable(path);
        if (f == nullptr) {
            return StorageResult::NOT_FOUND;
        }
        f->inUse = false;
        f->size  = 0U;
        return StorageResult::SUCCESS;
    }

    StorageResult renameFile(const char* fromPath, const char* toPath) override {
        if (!mounted_) {
            return StorageResult::NOT_INITIALIZED;
        }
        FileSlot* src = findMutable(fromPath);
        if (src == nullptr) {
            return StorageResult::NOT_FOUND;
        }
        removeFile(toPath);
        strncpy(src->path, toPath, sizeof(src->path) - 1U);
        src->path[sizeof(src->path) - 1U] = '\0';
        return StorageResult::SUCCESS;
    }

    bool fileExists(const char* path) const override { return mounted_ && find(path) != nullptr; }

    size_t fileSize(const char* path) const override {
        const FileSlot* f = mounted_ ? find(path) : nullptr;
        return (f != nullptr) ? f->size : 0U;
    }

    uint32_t getWriteCount() const override { return writeCount_; }
    uint32_t getBytesWritten() const override { return bytesWritten_; }

    // Fault-injection helpers
    void setCapacityBytes(uint32_t bytes) { capacityBytes_ = bytes; }
    void setFailMount(bool f) { failMount_ = f; }
    void setFailWrites(bool f) { failWrites_ = f; }
    void setFailReads(bool f) { failReads_ = f; }
    void injectPartialNextAppend(size_t maxBytesWritten) { partialWriteLimit_ = maxBytesWritten; }
    void corruptFileByte(const char* path, size_t offset) {
        FileSlot* f = findMutable(path);
        if (f != nullptr && offset < f->size) {
            f->data[offset] ^= 0x5AU;
        }
    }

private:
    struct FileSlot {
        bool    inUse;
        char    path[64];
        uint8_t data[kMaxFileBytes];
        size_t  size;
    };

    const FileSlot* find(const char* path) const {
        if (path == nullptr) {
            return nullptr;
        }
        for (size_t i = 0U; i < kMaxFiles; ++i) {
            if (files_[i].inUse && strcmp(files_[i].path, path) == 0) {
                return &files_[i];
            }
        }
        return nullptr;
    }

    FileSlot* findMutable(const char* path) { return const_cast<FileSlot*>(find(path)); }

    FileSlot* findOrCreate(const char* path) {
        FileSlot* f = findMutable(path);
        if (f != nullptr) {
            return f;
        }
        for (size_t i = 0U; i < kMaxFiles; ++i) {
            if (!files_[i].inUse) {
                files_[i].inUse = true;
                files_[i].size  = 0U;
                strncpy(files_[i].path, path, sizeof(files_[i].path) - 1U);
                files_[i].path[sizeof(files_[i].path) - 1U] = '\0';
                return &files_[i];
            }
        }
        return nullptr;
    }

    uint32_t capacityBytes_;
    bool     mounted_;
    bool     failMount_;
    bool     failWrites_;
    bool     failReads_;
    size_t   partialWriteLimit_;
    uint32_t writeCount_;
    uint32_t bytesWritten_;
    FileSlot files_[kMaxFiles];
};

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_MOCK_FILE_SYSTEM_H
