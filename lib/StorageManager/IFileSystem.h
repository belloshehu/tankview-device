#ifndef TANKVIEW_IFILE_SYSTEM_H
#define TANKVIEW_IFILE_SYSTEM_H

#include <stddef.h>
#include <stdint.h>

#include "StorageResult.h"

namespace tankview {
namespace storage {

// Abstract bounded filesystem interface (LittleFS on ESP32 datafs, MockFileSystem on native host).
// Invariant: mount() MUST NEVER automatically format the filesystem on failure.
class IFileSystem {
public:
    virtual ~IFileSystem() = default;

    virtual StorageResult mount() = 0;
    virtual void unmount() = 0;
    virtual bool isMounted() const = 0;

    virtual uint32_t totalBytes() const = 0;
    virtual uint32_t usedBytes() const = 0;
    virtual uint32_t freeBytes() const {
        const uint32_t t = totalBytes();
        const uint32_t u = usedBytes();
        return (t >= u) ? (t - u) : 0UL;
    }

    virtual StorageResult ensureDir(const char* path) = 0;
    virtual StorageResult appendBytes(const char* path, const uint8_t* data, size_t len) = 0;
    virtual StorageResult writeFile(const char* path, const uint8_t* data, size_t len) = 0;
    virtual StorageResult readSlice(const char* path, size_t offset, uint8_t* outBuf,
                                    size_t maxLen, size_t& outRead) const = 0;

    // Stream a file sequentially from start to EOF using a single open handle where supported.
    // Callback returns false to stop streaming early (e.g., client socket closed).
    virtual StorageResult streamFile(
        const char* path, uint8_t* chunkBuf, size_t chunkCap,
        bool (*onChunk)(const uint8_t* data, size_t len, void* ctx), void* ctx) const {
        if (!isMounted()) {
            return StorageResult::NOT_INITIALIZED;
        }
        if (path == nullptr || chunkBuf == nullptr || chunkCap == 0U || onChunk == nullptr) {
            return StorageResult::INVALID_DATA;
        }
        const size_t total = fileSize(path);
        size_t offset      = 0U;
        while (offset < total) {
            size_t got = 0U;
            const StorageResult r = readSlice(path, offset, chunkBuf, chunkCap, got);
            if (r != StorageResult::SUCCESS || got == 0U) {
                return (r == StorageResult::SUCCESS) ? StorageResult::READ_FAILED : r;
            }
            if (!onChunk(chunkBuf, got, ctx)) {
                return StorageResult::SUCCESS;
            }
            offset += got;
        }
        return StorageResult::SUCCESS;
    }

    virtual StorageResult truncateFile(const char* path, size_t newSize) = 0;
    virtual StorageResult removeFile(const char* path) = 0;
    virtual StorageResult renameFile(const char* fromPath, const char* toPath) = 0;
    virtual bool fileExists(const char* path) const = 0;
    virtual size_t fileSize(const char* path) const = 0;

    virtual uint32_t getWriteCount() const = 0;
    virtual uint32_t getBytesWritten() const = 0;
};

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_IFILE_SYSTEM_H
