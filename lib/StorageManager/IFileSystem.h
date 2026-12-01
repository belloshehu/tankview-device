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
