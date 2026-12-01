#ifndef TANKVIEW_ESP32_SYSTEM_HEALTH_PROVIDER_H
#define TANKVIEW_ESP32_SYSTEM_HEALTH_PROVIDER_H

#ifdef ARDUINO

#include "ISystemHealthProvider.h"

namespace tankview {
namespace syshealth {

class Esp32SystemHealthProvider : public ISystemHealthProvider {
public:
    SystemResetReason getResetReason() const override;
    uint32_t getFreeHeapBytes() const override;
    uint32_t getMinFreeHeapBytes() const override;
    bool isTaskHealthOk() const override { return true; }

    uint32_t getTotalHeapBytes() const override;
    uint32_t getInternalFreeHeapBytes() const override;
    uint32_t getLargestFreeBlockBytes() const override;
    uint32_t getPsramSizeBytes() const override;
    uint32_t getFreePsramBytes() const override;
    uint32_t getFlashChipSizeBytes() const override;
    uint32_t getSketchSizeBytes() const override;
    uint32_t getFreeSketchSpaceBytes() const override;
    uint32_t getCpuFreqMhz() const override;
    uint8_t  getChipCores() const override;
    uint8_t  getChipRevision() const override;
    const char* getChipModel() const override;
};

}  // namespace syshealth
}  // namespace tankview

#endif  // ARDUINO
#endif  // TANKVIEW_ESP32_SYSTEM_HEALTH_PROVIDER_H
