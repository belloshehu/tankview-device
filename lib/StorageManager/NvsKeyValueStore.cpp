#ifdef ARDUINO

#include "NvsKeyValueStore.h"

#include <string.h>

namespace tankview {
namespace storage {

NvsKeyValueStore::NvsKeyValueStore()
    : initialized_(false), writeCount_(0U), bytesWritten_(0U) {}

StorageResult NvsKeyValueStore::init() {
    Preferences prefs;
    if (!prefs.begin("tv_meta", false)) {
        initialized_ = false;
        return StorageResult::WRITE_FAILED;
    }
    prefs.end();
    initialized_ = true;
    return StorageResult::SUCCESS;
}

StorageResult NvsKeyValueStore::getBytes(const char* ns, const char* key, uint8_t* outBuf,
                                         size_t maxLen, size_t& outLen) {
    outLen = 0U;
    if (!initialized_) {
        return StorageResult::NOT_INITIALIZED;
    }
    if (ns == nullptr || key == nullptr || outBuf == nullptr) {
        return StorageResult::INVALID_DATA;
    }
    Preferences prefs;
    if (!prefs.begin(ns, true /* readOnly */)) {
        return StorageResult::NOT_FOUND;
    }
    const size_t stored = prefs.getBytesLength(key);
    if (stored == 0U) {
        prefs.end();
        return StorageResult::NOT_FOUND;
    }
    if (stored > maxLen) {
        prefs.end();
        return StorageResult::INVALID_DATA;
    }
    const size_t n = prefs.getBytes(key, outBuf, stored);
    prefs.end();
    if (n != stored) {
        return StorageResult::READ_FAILED;
    }
    outLen = n;
    return StorageResult::SUCCESS;
}

StorageResult NvsKeyValueStore::putBytes(const char* ns, const char* key, const uint8_t* data,
                                         size_t len) {
    if (!initialized_) {
        return StorageResult::NOT_INITIALIZED;
    }
    if (ns == nullptr || key == nullptr || data == nullptr || len == 0U) {
        return StorageResult::INVALID_DATA;
    }

    // Flash wear protection: skip NVS write if identical bytes are already stored.
    if (len <= 1024U) {
        uint8_t existing[1024];
        size_t existingLen = 0U;
        if (getBytes(ns, key, existing, sizeof(existing), existingLen) == StorageResult::SUCCESS &&
            existingLen == len && memcmp(existing, data, len) == 0) {
            return StorageResult::SUCCESS;
        }
    }

    Preferences prefs;
    if (!prefs.begin(ns, false)) {
        return StorageResult::WRITE_FAILED;
    }
    const size_t written = prefs.putBytes(key, data, len);
    prefs.end();
    if (written != len) {
        return StorageResult::WRITE_FAILED;
    }
    ++writeCount_;
    bytesWritten_ += static_cast<uint32_t>(written);
    return StorageResult::SUCCESS;
}

StorageResult NvsKeyValueStore::removeKey(const char* ns, const char* key) {
    if (!initialized_) {
        return StorageResult::NOT_INITIALIZED;
    }
    if (ns == nullptr || key == nullptr) {
        return StorageResult::INVALID_DATA;
    }
    Preferences prefs;
    if (!prefs.begin(ns, false)) {
        return StorageResult::WRITE_FAILED;
    }
    prefs.remove(key);
    prefs.end();
    return StorageResult::SUCCESS;
}

bool NvsKeyValueStore::hasKey(const char* ns, const char* key) {
    if (!initialized_ || ns == nullptr || key == nullptr) {
        return false;
    }
    Preferences prefs;
    if (!prefs.begin(ns, true)) {
        return false;
    }
    const bool found = prefs.getBytesLength(key) > 0U;
    prefs.end();
    return found;
}

}  // namespace storage
}  // namespace tankview

#endif  // ARDUINO
