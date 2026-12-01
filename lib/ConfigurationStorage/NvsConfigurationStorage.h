#ifndef TANKVIEW_NVS_CONFIGURATION_STORAGE_H
#define TANKVIEW_NVS_CONFIGURATION_STORAGE_H

#ifdef ARDUINO

#include <Preferences.h>

#include "IConfigurationStorage.h"

namespace tankview {
namespace storage {

// Minimal ESP32 NVS persistence backed by built-in Arduino-ESP32 Preferences.
// Avoids redundant flash writes by comparing CRC32 & revision against cached stored state.
class NvsConfigurationStorage : public IConfigurationStorage {
public:
    static constexpr const char* kNamespace = "tankview_cfg";
    static constexpr const char* kKeyBlob   = "sys_cfg_v1";

    NvsConfigurationStorage();

    StorageStatus init() override;
    bool isInitialized() const override { return initialized_; }
    StorageStatus load(PersistedSystemConfig& outConfig) override;
    StorageStatus save(const PersistedSystemConfig& config) override;
    StorageStatus erase() override;
    uint32_t getWriteCount() const override { return writeCount_; }

private:
    Preferences prefs_;
    bool        initialized_;
    bool        hasCachedCrc_;
    uint32_t    cachedCrc_;
    uint32_t    writeCount_;
};

}  // namespace storage
}  // namespace tankview

#endif  // ARDUINO
#endif  // TANKVIEW_NVS_CONFIGURATION_STORAGE_H
