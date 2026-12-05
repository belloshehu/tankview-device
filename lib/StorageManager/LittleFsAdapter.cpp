#ifdef ARDUINO

#include "LittleFsAdapter.h"

#include <LittleFS.h>
#include <string.h>

namespace tankview {
namespace storage {

LittleFsAdapter::LittleFsAdapter(const char* mountPoint, const char* partitionLabel)
    : mountPoint_(mountPoint),
      partitionLabel_(partitionLabel),
      mounted_(false),
      writeCount_(0U),
      bytesWritten_(0U) {}

StorageResult LittleFsAdapter::mount() {
    // STRICT INVARIANT: formatOnFail = false! Never silently erase user history on mount failure.
    if (!LittleFS.begin(false /* formatOnFail */, mountPoint_, 10U, partitionLabel_)) {
        mounted_ = false;
        return StorageResult::RECOVERY_REQUIRED;
    }
    mounted_ = true;
    return StorageResult::SUCCESS;
}

void LittleFsAdapter::unmount() {
    if (mounted_) {
        LittleFS.end();
        mounted_ = false;
    }
}

uint32_t LittleFsAdapter::totalBytes() const {
    return mounted_ ? static_cast<uint32_t>(LittleFS.totalBytes()) : 0UL;
}

uint32_t LittleFsAdapter::usedBytes() const {
    return mounted_ ? static_cast<uint32_t>(LittleFS.usedBytes()) : 0UL;
}

StorageResult LittleFsAdapter::ensureDir(const char* path) {
    if (!mounted_) {
        return StorageResult::NOT_INITIALIZED;
    }
    if (path == nullptr || path[0] != '/') {
        return StorageResult::INVALID_DATA;
    }
    if (LittleFS.exists(path)) {
        return StorageResult::SUCCESS;
    }
    return LittleFS.mkdir(path) ? StorageResult::SUCCESS : StorageResult::WRITE_FAILED;
}

StorageResult LittleFsAdapter::appendBytes(const char* path, const uint8_t* data, size_t len) {
    if (!mounted_) {
        return StorageResult::NOT_INITIALIZED;
    }
    if (path == nullptr || data == nullptr || len == 0U) {
        return StorageResult::INVALID_DATA;
    }
    if (freeBytes() < len + 4096UL) {
        return StorageResult::STORAGE_FULL;
    }
    File f = LittleFS.open(path, FILE_APPEND);
    if (!f) {
        return StorageResult::WRITE_FAILED;
    }
    const size_t n = f.write(data, len);
    f.flush();
    f.close();
    if (n != len) {
        return StorageResult::WRITE_FAILED;
    }
    ++writeCount_;
    bytesWritten_ += static_cast<uint32_t>(n);
    return StorageResult::SUCCESS;
}

StorageResult LittleFsAdapter::writeFile(const char* path, const uint8_t* data, size_t len) {
    if (!mounted_) {
        return StorageResult::NOT_INITIALIZED;
    }
    if (path == nullptr || (len > 0U && data == nullptr)) {
        return StorageResult::INVALID_DATA;
    }
    File f = LittleFS.open(path, FILE_WRITE);
    if (!f) {
        return StorageResult::WRITE_FAILED;
    }
    const size_t n = (len > 0U) ? f.write(data, len) : 0U;
    f.flush();
    f.close();
    if (n != len) {
        return StorageResult::WRITE_FAILED;
    }
    ++writeCount_;
    bytesWritten_ += static_cast<uint32_t>(n);
    return StorageResult::SUCCESS;
}

StorageResult LittleFsAdapter::readSlice(const char* path, size_t offset, uint8_t* outBuf,
                                         size_t maxLen, size_t& outRead) const {
    outRead = 0U;
    if (!mounted_) {
        return StorageResult::NOT_INITIALIZED;
    }
    if (path == nullptr || outBuf == nullptr) {
        return StorageResult::INVALID_DATA;
    }
    if (!LittleFS.exists(path)) {
        return StorageResult::NOT_FOUND;
    }
    File f = LittleFS.open(path, FILE_READ);
    if (!f) {
        return StorageResult::READ_FAILED;
    }
    if (offset > 0U && !f.seek(offset)) {
        f.close();
        return StorageResult::READ_FAILED;
    }
    outRead = f.read(outBuf, maxLen);
    f.close();
    return StorageResult::SUCCESS;
}

StorageResult LittleFsAdapter::streamFile(
    const char* path, uint8_t* chunkBuf, size_t chunkCap,
    bool (*onChunk)(const uint8_t* data, size_t len, void* ctx), void* ctx) const {
    if (!mounted_) {
        return StorageResult::NOT_INITIALIZED;
    }
    if (path == nullptr || chunkBuf == nullptr || chunkCap == 0U || onChunk == nullptr) {
        return StorageResult::INVALID_DATA;
    }
    File f = LittleFS.open(path, FILE_READ);
    if (!f) {
        return StorageResult::NOT_FOUND;
    }
    for (;;) {
        const size_t got = f.read(chunkBuf, chunkCap);
        if (got == 0U) {
            break;
        }
        if (!onChunk(chunkBuf, got, ctx)) {
            f.close();
            return StorageResult::SUCCESS;
        }
    }
    f.close();
    return StorageResult::SUCCESS;
}

StorageResult LittleFsAdapter::truncateFile(const char* path, size_t newSize) {
    if (!mounted_) {
        return StorageResult::NOT_INITIALIZED;
    }
    if (!LittleFS.exists(path)) {
        return StorageResult::NOT_FOUND;
    }
    const size_t cur = fileSize(path);
    if (newSize >= cur) {
        return StorageResult::SUCCESS;
    }
    if (newSize == 0U) {
        return writeFile(path, nullptr, 0U);
    }

    // Rewrite clean prefix via temp file (bounded chunks, zero heap churn)
    const char* tmpPath = "/history/_trunc.tmp";
    File src            = LittleFS.open(path, FILE_READ);
    File dst            = LittleFS.open(tmpPath, FILE_WRITE);
    if (!src || !dst) {
        if (src) {
            src.close();
        }
        if (dst) {
            dst.close();
        }
        return StorageResult::WRITE_FAILED;
    }
    uint8_t buf[256];
    size_t remaining = newSize;
    while (remaining > 0U) {
        const size_t chunk = (remaining < sizeof(buf)) ? remaining : sizeof(buf);
        const size_t r     = src.read(buf, chunk);
        if (r == 0U) {
            break;
        }
        if (dst.write(buf, r) != r) {
            src.close();
            dst.close();
            LittleFS.remove(tmpPath);
            return StorageResult::WRITE_FAILED;
        }
        remaining -= r;
    }
    src.close();
    dst.flush();
    dst.close();
    LittleFS.remove(path);
    return LittleFS.rename(tmpPath, path) ? StorageResult::SUCCESS : StorageResult::WRITE_FAILED;
}

StorageResult LittleFsAdapter::removeFile(const char* path) {
    if (!mounted_) {
        return StorageResult::NOT_INITIALIZED;
    }
    if (!LittleFS.exists(path)) {
        return StorageResult::NOT_FOUND;
    }
    return LittleFS.remove(path) ? StorageResult::SUCCESS : StorageResult::WRITE_FAILED;
}

StorageResult LittleFsAdapter::renameFile(const char* fromPath, const char* toPath) {
    if (!mounted_) {
        return StorageResult::NOT_INITIALIZED;
    }
    if (!LittleFS.exists(fromPath)) {
        return StorageResult::NOT_FOUND;
    }
    if (LittleFS.exists(toPath)) {
        LittleFS.remove(toPath);
    }
    return LittleFS.rename(fromPath, toPath) ? StorageResult::SUCCESS : StorageResult::WRITE_FAILED;
}

bool LittleFsAdapter::fileExists(const char* path) const {
    return mounted_ && path != nullptr && LittleFS.exists(path);
}

size_t LittleFsAdapter::fileSize(const char* path) const {
    if (!mounted_ || path == nullptr || !LittleFS.exists(path)) {
        return 0U;
    }
    File f = LittleFS.open(path, FILE_READ);
    if (!f) {
        return 0U;
    }
    const size_t sz = f.size();
    f.close();
    return sz;
}

}  // namespace storage
}  // namespace tankview

#endif  // ARDUINO
