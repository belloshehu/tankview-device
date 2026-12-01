#ifndef TANKVIEW_ISYSTEM_HEALTH_PROVIDER_H
#define TANKVIEW_ISYSTEM_HEALTH_PROVIDER_H

#include <stdint.h>

#include "ResetReason.h"

namespace tankview {
namespace syshealth {

class ISystemHealthProvider {
public:
    virtual ~ISystemHealthProvider() = default;

    virtual SystemResetReason getResetReason() const = 0;
    virtual uint32_t getFreeHeapBytes() const = 0;
    virtual uint32_t getMinFreeHeapBytes() const = 0;
    virtual bool isTaskHealthOk() const = 0;

    // Phase 14 Extended ESP32 Runtime Hardware & Internal 8-bit Heap Diagnostics
    // Default implementations keep host/native mocks backward-compatible.
    virtual uint32_t getTotalHeapBytes() const { return 327680UL; }
    virtual uint32_t getInternalFreeHeapBytes() const { return getFreeHeapBytes(); }
    virtual uint32_t getLargestFreeBlockBytes() const { return getFreeHeapBytes() / 2UL; }
    virtual uint32_t getPsramSizeBytes() const { return 0UL; }
    virtual uint32_t getFreePsramBytes() const { return 0UL; }
    virtual uint32_t getFlashChipSizeBytes() const { return 4194304UL; }
    virtual uint32_t getSketchSizeBytes() const { return 0UL; }
    virtual uint32_t getFreeSketchSpaceBytes() const { return 1507328UL; }
    virtual uint32_t getCpuFreqMhz() const { return 240UL; }
    virtual uint8_t  getChipCores() const { return 2U; }
    virtual uint8_t  getChipRevision() const { return 0U; }
    virtual const char* getChipModel() const { return "HOST_NATIVE_SIM"; }
};

}  // namespace syshealth
}  // namespace tankview

#endif  // TANKVIEW_ISYSTEM_HEALTH_PROVIDER_H
