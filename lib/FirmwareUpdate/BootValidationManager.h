#ifndef TANKVIEW_BOOT_VALIDATION_MANAGER_H
#define TANKVIEW_BOOT_VALIDATION_MANAGER_H

#include <stdint.h>

#include "FirmwareUpdateTypes.h"
#include "HalInterfaces.h"
#include "IKeyValueStore.h"
#include "UpdateTransportAdapter.h"

namespace tankview {
namespace ota {

struct BootHealthInputs {
    bool     configLoadedOk;
    bool     halInitializedOk;
    bool     safetyInitializedOk;
    bool     pumpControllerOk;
    bool     pumpRelaySafeOff;
    bool     storageCompatibleOk;
    bool     controlTaskHealthy;
    bool     watchdogHealthy;
    uint32_t freeHeapBytes;
    uint32_t uptimeMs;
};

// Post-OTA boot validation and automatic rollback coordinator (Phase 17 Sections 21 & 22).
// - Works 100% offline (never requires internet connectivity).
// - Never energizes the physical pump to validate firmware!
// - Tracks consecutive startup failures in NVS ("tv_ota/boot_fail") for crash-loop detection.
class BootValidationManager {
public:
    static constexpr const char* kOtaNamespace      = "tv_ota";
    static constexpr const char* kKeyBootFailCount  = "boot_fail";
    static constexpr const char* kKeyLastResult     = "last_res";

    BootValidationManager(IOtaPartitionAdapter& partitionAdapter,
                          storage::IKeyValueStore* kv = nullptr);

    // Called once during early boot; checks ESP_OTA_IMG_PENDING_VERIFY & increments crash counter.
    void beginBootTracking();

    // Evaluated periodically from Core 0 NetworkTask until confirmed valid or rolled back.
    // Returns true once validation finishes (pass or fail/rollback).
    bool evaluate(const BootHealthInputs& inputs);

    bool isPendingVerify() const { return report_.pendingVerify; }
    bool isBootLoopDetected() const { return bootLoopDetected_; }
    const BootValidationReport& getReport() const { return report_; }

    void clearBootFailureCounter();

private:
    IOtaPartitionAdapter&    partition_;
    storage::IKeyValueStore* kv_;
    BootValidationReport     report_;
    bool                     bootLoopDetected_;
    bool                     trackingStarted_;
};

}  // namespace ota
}  // namespace tankview

#endif  // TANKVIEW_BOOT_VALIDATION_MANAGER_H
