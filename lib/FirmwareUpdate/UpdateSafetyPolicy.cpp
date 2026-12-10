#include "UpdateSafetyPolicy.h"

#include "app_config.h"

namespace tankview {
namespace ota {

UpdateSafetyPolicy::UpdateSafetyPolicy(pump::PumpController* pumpController,
                                       safety::SafetyManager* safetyManager,
                                       resources::ResourceManager* resourceManager)
    : pump_(pumpController),
      safety_(safetyManager),
      resources_(resourceManager),
      pauseServicesFn_(nullptr),
      pauseServicesCtx_(nullptr),
      maintenanceHeld_(false) {}

SafetyPrecheckResult UpdateSafetyPolicy::prepareForUpdate(uint32_t expectedImageBytes,
                                                          uint32_t targetSlotCapacityBytes,
                                                          bool hasPhysicalPumpFeedback) {
    SafetyPrecheckResult res{};
    res.permitted                = false;
    res.error                    = FirmwareUpdateError::ERR_SAFETY_REJECTED;
    res.physicalPumpStopVerified = false;
    res.detail                   = "safety_check_failed";

    if (expectedImageBytes == 0UL || expectedImageBytes > targetSlotCapacityBytes) {
        res.error  = FirmwareUpdateError::ERR_IMAGE_TOO_LARGE;
        res.detail = "image_exceeds_target_slot";
        return res;
    }

    // 1. Check ResourceManager heap & pressure before touching flash
    if (resources_ != nullptr) {
        const resources::ResourceTelemetrySnapshot snap = resources_->getSnapshot();
        if (snap.pressureState == resources::ResourcePressureState::PRESSURE_CRITICAL ||
            snap.freeInternalHeapBytes < app_config::OTA_MIN_FREE_HEAP_BYTES ||
            snap.largestFreeBlockBytes < app_config::OTA_MIN_LARGEST_BLOCK_BYTES) {
            res.error  = FirmwareUpdateError::ERR_INSUFFICIENT_HEAP;
            res.detail = "insufficient_heap_for_ota";
            return res;
        }
    }

    // 2. Establish safe pump maintenance inhibit (cancels pending starts, stops pump cleanly)
    if (safety_ != nullptr) {
        safety_->setMaintenanceInhibit(true);
    }
    if (pump_ != nullptr) {
        (void)pump_->enterMaintenanceInhibit("firmware_update");
        if (pump_->isRelayCommandedOn()) {
            if (safety_ != nullptr) {
                safety_->setMaintenanceInhibit(false);
            }
            res.error  = FirmwareUpdateError::ERR_PUMP_NOT_SAFE_OFF;
            res.detail = "pump_relay_still_energized";
            return res;
        }
    }

    // 3. Pause optional non-critical services (BLE, non-admin WS, background training/flushes)
    if (pauseServicesFn_ != nullptr) {
        pauseServicesFn_(pauseServicesCtx_, true);
    }

    maintenanceHeld_             = true;
    res.permitted                = true;
    res.error                    = FirmwareUpdateError::ERR_NONE;
    res.physicalPumpStopVerified = hasPhysicalPumpFeedback;  // Honest: false without HW sensor!
    res.detail                   = "maintenance_inhibit_active";
    return res;
}

void UpdateSafetyPolicy::releaseAfterAbort() {
    if (pauseServicesFn_ != nullptr) {
        pauseServicesFn_(pauseServicesCtx_, false);
    }
    if (pump_ != nullptr && maintenanceHeld_) {
        (void)pump_->exitMaintenanceInhibit();  // Never auto-starts pump; preserves prior lockout
    }
    if (safety_ != nullptr) {
        safety_->setMaintenanceInhibit(false);
    }
    maintenanceHeld_ = false;
}

}  // namespace ota
}  // namespace tankview
