#ifndef TANKVIEW_UPDATE_SAFETY_POLICY_H
#define TANKVIEW_UPDATE_SAFETY_POLICY_H

#include <stdint.h>

#include "FirmwareUpdateTypes.h"
#include "PumpController.h"
#include "ResourceManager.h"
#include "SafetyManager.h"

namespace tankview {
namespace ota {

struct SafetyPrecheckResult {
    bool                permitted;
    FirmwareUpdateError error;
    bool                physicalPumpStopVerified;  // Strictly FALSE unless physical feedback sensor exists!
    const char*         detail;
};

// Enforces pump safety, maintenance state, and ResourceManager admission before and during OTA
// (Phase 17 Sections 20 & 32). Never weakens safety interlocks or claims unverified physical stop.
class UpdateSafetyPolicy {
public:
    using OptionalServicePauseFn = void (*)(void* ctx, bool pause);

    UpdateSafetyPolicy(pump::PumpController* pumpController,
                       safety::SafetyManager* safetyManager,
                       resources::ResourceManager* resourceManager);

    void setOptionalServicePauseHandler(OptionalServicePauseFn fn, void* ctx) {
        pauseServicesFn_  = fn;
        pauseServicesCtx_ = ctx;
    }

    // Establishes safe maintenance state: inhibits pump starts, cancels pending starts,
    // stops running pump, checks heap/largest-block/slot budget, and pauses optional services.
    SafetyPrecheckResult prepareForUpdate(uint32_t expectedImageBytes,
                                          uint32_t targetSlotCapacityBytes,
                                          bool hasPhysicalPumpFeedback = false);

    // Releases maintenance inhibit & resumes optional services on cancel/failure (never auto-starts pump!).
    void releaseAfterAbort();

    bool isMaintenanceHeld() const { return maintenanceHeld_; }

private:
    pump::PumpController*       pump_;
    safety::SafetyManager*      safety_;
    resources::ResourceManager* resources_;
    OptionalServicePauseFn      pauseServicesFn_;
    void*                       pauseServicesCtx_;
    bool                        maintenanceHeld_;
};

}  // namespace ota
}  // namespace tankview

#endif  // TANKVIEW_UPDATE_SAFETY_POLICY_H
