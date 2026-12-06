#ifndef TANKVIEW_FIRMWARE_RECOVERY_MANAGER_H
#define TANKVIEW_FIRMWARE_RECOVERY_MANAGER_H

#include <stdint.h>

#include "FirmwareUpdateTypes.h"
#include "PumpController.h"
#include "SafetyManager.h"
#include "SecurityAuditService.h"

namespace tankview {
namespace ota {

// Restricted Device Recovery Mode coordinator (Phase 17 Section 28).
// - Keeps the pump hard-inhibited OFF and preserves all active safety restrictions.
// - Disables optional workloads (BLE, Prediction, Maintenance, history writes).
// - Never auto-formats LittleFS and never grants unrestricted admin access.
class FirmwareRecoveryManager {
public:
    FirmwareRecoveryManager(pump::PumpController* pump,
                            safety::SafetyManager* safety,
                            auth::SecurityAuditService* audit = nullptr);

    void enterRecoveryMode(RecoveryReason reason, const char* detail,
                           uint8_t consecutiveBootFailures = 0U);

    // Requires explicit authorized operator recovery (physical confirmation); never auto-starts pump.
    bool exitRecoveryMode(bool physicallyAuthorized);

    bool isRecoveryActive() const { return status_.active; }
    const RecoveryModeStatus& getStatus() const { return status_; }

private:
    pump::PumpController*       pump_;
    safety::SafetyManager*      safety_;
    auth::SecurityAuditService* audit_;
    RecoveryModeStatus          status_;
};

}  // namespace ota
}  // namespace tankview

#endif  // TANKVIEW_FIRMWARE_RECOVERY_MANAGER_H
