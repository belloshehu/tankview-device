#include "FirmwareRecoveryManager.h"

#include <string.h>

namespace tankview {
namespace ota {

FirmwareRecoveryManager::FirmwareRecoveryManager(pump::PumpController* pump,
                                                 safety::SafetyManager* safety,
                                                 auth::SecurityAuditService* audit)
    : pump_(pump), safety_(safety), audit_(audit), status_{} {}

void FirmwareRecoveryManager::enterRecoveryMode(RecoveryReason reason, const char* detail,
                                                uint8_t consecutiveBootFailures) {
    status_.active                   = true;
    status_.reason                   = reason;
    status_.pumpInhibited            = true;
    status_.optionalServicesDisabled = true;
    status_.consecutiveBootFailures  = consecutiveBootFailures;
    memset(status_.detail, 0, sizeof(status_.detail));
    if (detail != nullptr) {
        strncpy(status_.detail, detail, sizeof(status_.detail) - 1U);
    }

    // Hard-inhibit pump actuation; preserve existing safety lockouts.
    if (safety_ != nullptr) {
        safety_->setMaintenanceInhibit(true);
    }
    if (pump_ != nullptr) {
        (void)pump_->enterMaintenanceInhibit("recovery_mode");
    }
    if (audit_ != nullptr) {
        audit_->recordEvent(auth::SecurityAuditEventType::AUDIT_RECOVERY_MODE, 0UL, "recovery",
                            true, recoveryReasonToStr(reason), true);
    }
}

bool FirmwareRecoveryManager::exitRecoveryMode(bool physicallyAuthorized) {
    if (!status_.active) {
        return true;
    }
    if (!physicallyAuthorized) {
        if (audit_ != nullptr) {
            audit_->recordEvent(auth::SecurityAuditEventType::AUDIT_RECOVERY_MODE, 0UL, "recovery",
                                false, "exit_unauthorized");
        }
        return false;
    }

    status_.active                   = false;
    status_.reason                   = RecoveryReason::REC_NONE;
    status_.pumpInhibited            = false;
    status_.optionalServicesDisabled = false;
    strncpy(status_.detail, "recovery_cleared_reboot_required", sizeof(status_.detail) - 1U);

    if (pump_ != nullptr) {
        (void)pump_->exitMaintenanceInhibit();  // Never auto-starts pump!
    }
    if (safety_ != nullptr) {
        safety_->setMaintenanceInhibit(false);
    }
    if (audit_ != nullptr) {
        audit_->recordEvent(auth::SecurityAuditEventType::AUDIT_RECOVERY_MODE, 0UL, "recovery",
                            true, "recovery_exited", true);
    }
    return true;
}

}  // namespace ota
}  // namespace tankview
