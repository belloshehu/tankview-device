#ifndef TANKVIEW_MOCK_KEY_VALUE_STORE_H
#define TANKVIEW_MOCK_KEY_VALUE_STORE_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "IKeyValueStore.h"

namespace tankview {
namespace storage {

// Deterministic in-memory KV store for host tests with full fault injection.
class MockKeyValueStore : public IKeyValueStore {
public:
    static constexpr size_t kMaxEntries = 32U;
    static constexpr size_t kMaxValSize = 1536U;

    MockKeyValueStore()
        : initialized_(false),
          failInit_(false),
          failWrites_(false),
          failReads_(false),
          failNextWriteCount_(0U),
          writeCount_(0U),
          bytesWritten_(0U) {
        for (size_t i = 0U; i < kMaxEntries; ++i) {
            entries_[i].inUse = false;
            entries_[i].len   = 0U;
        }
    }

    StorageResult init() override {
        if (failInit_) {
            initialized_ = false;
            return StorageResult::WRITE_FAILED;
        }
        initialized_ = true;
        return StorageResult::SUCCESS;
    }

    bool isInitialized() const override { return initialized_; }

    StorageResult getBytes(const char* ns, const char* key, uint8_t* outBuf, size_t maxLen,
                           size_t& outLen) override {
        outLen = 0U;
        if (!initialized_) {
            return StorageResult::NOT_INITIALIZED;
        }
        if (failReads_) {
            return StorageResult::READ_FAILED;
        }
        const Entry* e = find(ns, key);
        if (e == nullptr) {
            return StorageResult::NOT_FOUND;
        }
        if (e->len > maxLen) {
            return StorageResult::INVALID_DATA;
        }
        memcpy(outBuf, e->data, e->len);
        outLen = e->len;
        return StorageResult::SUCCESS;
    }

    StorageResult putBytes(const char* ns, const char* key, const uint8_t* data,
                           size_t len) override {
        if (!initialized_) {
            return StorageResult::NOT_INITIALIZED;
        }
        if (failWrites_) {
            return StorageResult::WRITE_FAILED;
        }
        if (failNextWriteCount_ > 0U) {
            --failNextWriteCount_;
            return StorageResult::WRITE_FAILED;
        }
        if (ns == nullptr || key == nullptr || data == nullptr || len == 0U || len > kMaxValSize) {
            return StorageResult::INVALID_DATA;
        }

        Entry* existing = findMutable(ns, key);
        if (existing != nullptr) {
            if (existing->len == len && memcmp(existing->data, data, len) == 0) {
                return StorageResult::SUCCESS;  // Avoid redundant flash write
            }
            memcpy(existing->data, data, len);
            existing->len = len;
            ++writeCount_;
            bytesWritten_ += static_cast<uint32_t>(len);
            return StorageResult::SUCCESS;
        }

        for (size_t i = 0U; i < kMaxEntries; ++i) {
            if (!entries_[i].inUse) {
                strncpy(entries_[i].ns, ns, sizeof(entries_[i].ns) - 1U);
                entries_[i].ns[sizeof(entries_[i].ns) - 1U] = '\0';
                strncpy(entries_[i].key, key, sizeof(entries_[i].key) - 1U);
                entries_[i].key[sizeof(entries_[i].key) - 1U] = '\0';
                memcpy(entries_[i].data, data, len);
                entries_[i].len   = len;
                entries_[i].inUse = true;
                ++writeCount_;
                bytesWritten_ += static_cast<uint32_t>(len);
                return StorageResult::SUCCESS;
            }
        }
        return StorageResult::STORAGE_FULL;
    }

    StorageResult removeKey(const char* ns, const char* key) override {
        if (!initialized_) {
            return StorageResult::NOT_INITIALIZED;
        }
        Entry* e = findMutable(ns, key);
        if (e != nullptr) {
            e->inUse = false;
            e->len   = 0U;
        }
        return StorageResult::SUCCESS;
    }

    bool hasKey(const char* ns, const char* key) override {
        return initialized_ && find(ns, key) != nullptr;
    }

    uint32_t getWriteCount() const override { return writeCount_; }
    uint32_t getBytesWritten() const override { return bytesWritten_; }

    // Fault injection helpers
    void setFailInit(bool f) { failInit_ = f; }
    void setFailWrites(bool f) { failWrites_ = f; }
    void setFailReads(bool f) { failReads_ = f; }
    void failNextWrites(uint8_t n) { failNextWriteCount_ = n; }
    void corruptKeyByte(const char* ns, const char* key, size_t offset) {
        Entry* e = findMutable(ns, key);
        if (e != nullptr && offset < e->len) {
            e->data[offset] ^= 0xFFU;
        }
    }
    void truncateKey(const char* ns, const char* key, size_t newLen) {
        Entry* e = findMutable(ns, key);
        if (e != nullptr && newLen < e->len) {
            e->len = newLen;
        }
    }

private:
    struct Entry {
        bool    inUse;
        char    ns[20];
        char    key[20];
        uint8_t data[kMaxValSize];
        size_t  len;
    };

    const Entry* find(const char* ns, const char* key) const {
        if (ns == nullptr || key == nullptr) {
            return nullptr;
        }
        for (size_t i = 0U; i < kMaxEntries; ++i) {
            if (entries_[i].inUse && strcmp(entries_[i].ns, ns) == 0 &&
                strcmp(entries_[i].key, key) == 0) {
                return &entries_[i];
            }
        }
        return nullptr;
    }

    Entry* findMutable(const char* ns, const char* key) {
        return const_cast<Entry*>(find(ns, key));
    }

    bool     initialized_;
    bool     failInit_;
    bool     failWrites_;
    bool     failReads_;
    uint8_t  failNextWriteCount_;
    uint32_t writeCount_;
    uint32_t bytesWritten_;
    Entry    entries_[kMaxEntries];
};

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_MOCK_KEY_VALUE_STORE_H
