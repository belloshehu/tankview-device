#ifndef TANKVIEW_NVS_KEY_VALUE_STORE_H
#define TANKVIEW_NVS_KEY_VALUE_STORE_H

#ifdef ARDUINO

#include <Preferences.h>

#include "IKeyValueStore.h"

namespace tankview {
namespace storage {

// ESP32 NVS key-value backend using built-in Arduino-ESP32 Preferences.
// Automatically avoids redundant flash writes when stored bytes are identical.
class NvsKeyValueStore : public IKeyValueStore {
public:
    NvsKeyValueStore();

    StorageResult init() override;
    bool isInitialized() const override { return initialized_; }

    StorageResult getBytes(const char* ns, const char* key, uint8_t* outBuf, size_t maxLen,
                           size_t& outLen) override;
    StorageResult putBytes(const char* ns, const char* key, const uint8_t* data,
                           size_t len) override;
    StorageResult removeKey(const char* ns, const char* key) override;
    bool hasKey(const char* ns, const char* key) override;

    uint32_t getWriteCount() const override { return writeCount_; }
    uint32_t getBytesWritten() const override { return bytesWritten_; }

private:
    bool     initialized_;
    uint32_t writeCount_;
    uint32_t bytesWritten_;
};

}  // namespace storage
}  // namespace tankview

#endif  // ARDUINO
#endif  // TANKVIEW_NVS_KEY_VALUE_STORE_H
