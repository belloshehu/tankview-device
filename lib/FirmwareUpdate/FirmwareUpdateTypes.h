#ifndef TANKVIEW_FIRMWARE_UPDATE_TYPES_H
#define TANKVIEW_FIRMWARE_UPDATE_TYPES_H

#include <stddef.h>
#include <stdint.h>

namespace tankview {
namespace ota {

// All 15 explicit firmware update lifecycle states (Phase 17 Section 15)
enum class FirmwareUpdateState : uint8_t {
    IDLE = 0,
    CHECKING,
    UPDATE_AVAILABLE,
    AUTHORIZATION_REQUIRED,
    PREPARING,
    DOWNLOADING,
    VERIFYING,
    READY_TO_REBOOT,
    REBOOTING,
    VALIDATING_BOOT,
    COMPLETED,
    FAILED,
    ROLLBACK_REQUIRED,
    ROLLED_BACK,
    RECOVERY_REQUIRED
};

inline const char* otaStateToStr(FirmwareUpdateState s) {
    switch (s) {
        case FirmwareUpdateState::IDLE:                   return "IDLE";
        case FirmwareUpdateState::CHECKING:               return "CHECKING";
        case FirmwareUpdateState::UPDATE_AVAILABLE:       return "UPDATE_AVAILABLE";
        case FirmwareUpdateState::AUTHORIZATION_REQUIRED: return "AUTHORIZATION_REQUIRED";
        case FirmwareUpdateState::PREPARING:              return "PREPARING";
        case FirmwareUpdateState::DOWNLOADING:            return "DOWNLOADING";
        case FirmwareUpdateState::VERIFYING:              return "VERIFYING";
        case FirmwareUpdateState::READY_TO_REBOOT:        return "READY_TO_REBOOT";
        case FirmwareUpdateState::REBOOTING:              return "REBOOTING";
        case FirmwareUpdateState::VALIDATING_BOOT:        return "VALIDATING_BOOT";
        case FirmwareUpdateState::COMPLETED:              return "COMPLETED";
        case FirmwareUpdateState::FAILED:                 return "FAILED";
        case FirmwareUpdateState::ROLLBACK_REQUIRED:      return "ROLLBACK_REQUIRED";
        case FirmwareUpdateState::ROLLED_BACK:            return "ROLLED_BACK";
        case FirmwareUpdateState::RECOVERY_REQUIRED:      return "RECOVERY_REQUIRED";
        default:                                          return "UNKNOWN";
    }
}

enum class FirmwareUpdateError : uint8_t {
    ERR_NONE = 0,
    ERR_BUSY,
    ERR_INVALID_STATE,
    ERR_UNAUTHORIZED,
    ERR_PHYSICAL_AUTH_REQUIRED,
    ERR_MANIFEST_INVALID,
    ERR_INCOMPATIBLE_PRODUCT,
    ERR_INCOMPATIBLE_HARDWARE,
    ERR_CHANNEL_REJECTED,
    ERR_SCHEMA_INCOMPATIBLE,
    ERR_DOWNGRADE_BLOCKED,
    ERR_IMAGE_TOO_LARGE,
    ERR_SIZE_MISMATCH,
    ERR_DIGEST_MISMATCH,
    ERR_SIGNATURE_INVALID,
    ERR_SIGNING_KEY_UNCONFIGURED,
    ERR_PUMP_NOT_SAFE_OFF,
    ERR_SAFETY_REJECTED,
    ERR_INSUFFICIENT_HEAP,
    ERR_PARTITION_UNAVAILABLE,
    ERR_FLASH_WRITE_FAILED,
    ERR_TRANSFER_INTERRUPTED,
    ERR_CANCELLED,
    ERR_BOOT_VALIDATION_FAILED,
    ERR_ROLLBACK_UNSUPPORTED,
    ERR_RECOVERY_ACTIVE
};

inline const char* otaErrorToStr(FirmwareUpdateError e) {
    switch (e) {
        case FirmwareUpdateError::ERR_NONE:                     return "NONE";
        case FirmwareUpdateError::ERR_BUSY:                     return "BUSY";
        case FirmwareUpdateError::ERR_INVALID_STATE:            return "INVALID_STATE";
        case FirmwareUpdateError::ERR_UNAUTHORIZED:             return "UNAUTHORIZED";
        case FirmwareUpdateError::ERR_PHYSICAL_AUTH_REQUIRED:   return "PHYSICAL_AUTH_REQUIRED";
        case FirmwareUpdateError::ERR_MANIFEST_INVALID:         return "MANIFEST_INVALID";
        case FirmwareUpdateError::ERR_INCOMPATIBLE_PRODUCT:     return "INCOMPATIBLE_PRODUCT";
        case FirmwareUpdateError::ERR_INCOMPATIBLE_HARDWARE:    return "INCOMPATIBLE_HARDWARE";
        case FirmwareUpdateError::ERR_CHANNEL_REJECTED:         return "CHANNEL_REJECTED";
        case FirmwareUpdateError::ERR_SCHEMA_INCOMPATIBLE:      return "SCHEMA_INCOMPATIBLE";
        case FirmwareUpdateError::ERR_DOWNGRADE_BLOCKED:        return "DOWNGRADE_BLOCKED";
        case FirmwareUpdateError::ERR_IMAGE_TOO_LARGE:          return "IMAGE_TOO_LARGE";
        case FirmwareUpdateError::ERR_SIZE_MISMATCH:            return "SIZE_MISMATCH";
        case FirmwareUpdateError::ERR_DIGEST_MISMATCH:          return "DIGEST_MISMATCH";
        case FirmwareUpdateError::ERR_SIGNATURE_INVALID:        return "SIGNATURE_INVALID";
        case FirmwareUpdateError::ERR_SIGNING_KEY_UNCONFIGURED: return "SIGNING_KEY_UNCONFIGURED";
        case FirmwareUpdateError::ERR_PUMP_NOT_SAFE_OFF:        return "PUMP_NOT_SAFE_OFF";
        case FirmwareUpdateError::ERR_SAFETY_REJECTED:          return "SAFETY_REJECTED";
        case FirmwareUpdateError::ERR_INSUFFICIENT_HEAP:        return "INSUFFICIENT_HEAP";
        case FirmwareUpdateError::ERR_PARTITION_UNAVAILABLE:    return "PARTITION_UNAVAILABLE";
        case FirmwareUpdateError::ERR_FLASH_WRITE_FAILED:       return "FLASH_WRITE_FAILED";
        case FirmwareUpdateError::ERR_TRANSFER_INTERRUPTED:     return "TRANSFER_INTERRUPTED";
        case FirmwareUpdateError::ERR_CANCELLED:                return "CANCELLED";
        case FirmwareUpdateError::ERR_BOOT_VALIDATION_FAILED:   return "BOOT_VALIDATION_FAILED";
        case FirmwareUpdateError::ERR_ROLLBACK_UNSUPPORTED:     return "ROLLBACK_UNSUPPORTED";
        case FirmwareUpdateError::ERR_RECOVERY_ACTIVE:          return "RECOVERY_ACTIVE";
        default:                                                return "UNKNOWN";
    }
}

enum class RecoveryReason : uint8_t {
    REC_NONE = 0,
    REC_BOOT_LOOP,
    REC_CONFIG_CORRUPTED,
    REC_STORAGE_INIT_FAILED,
    REC_AUTH_CORRUPTED,
    REC_BOOT_VALIDATION_FAILED,
    REC_RESOURCE_EXHAUSTION,
    REC_MANUAL_BUTTON_CHORD
};

inline const char* recoveryReasonToStr(RecoveryReason r) {
    switch (r) {
        case RecoveryReason::REC_NONE:                   return "NONE";
        case RecoveryReason::REC_BOOT_LOOP:              return "BOOT_LOOP";
        case RecoveryReason::REC_CONFIG_CORRUPTED:       return "CONFIG_CORRUPTED";
        case RecoveryReason::REC_STORAGE_INIT_FAILED:    return "STORAGE_INIT_FAILED";
        case RecoveryReason::REC_AUTH_CORRUPTED:         return "AUTH_CORRUPTED";
        case RecoveryReason::REC_BOOT_VALIDATION_FAILED: return "BOOT_VALIDATION_FAILED";
        case RecoveryReason::REC_RESOURCE_EXHAUSTION:    return "RESOURCE_EXHAUSTION";
        case RecoveryReason::REC_MANUAL_BUTTON_CHORD:    return "MANUAL_BUTTON_CHORD";
        default:                                         return "UNKNOWN";
    }
}

// Compact versioned release manifest (Phase 17 Section 16).
// Cryptographically bound to firmware binary via ECDSA P-256 signature over canonical fields.
struct FirmwareReleaseManifest {
    uint8_t  manifestVersion;
    char     productId[24];
    char     hardwareCompat[12];
    char     firmwareVersion[24];
    char     buildId[24];
    uint32_t imageSizeBytes;
    char     imageSha256[65];
    char     signatureAlgorithm[24];
    char     signingKeyId[32];
    char     signatureBase64[160];
    uint16_t minBootloaderVersion;
    uint16_t configSchemaVersion;
    uint16_t storageSchemaVersion;
    char     releaseChannel[12];
    char     releaseNotesId[32];
    uint32_t minSecurityVersion;
};

struct FirmwareUpdateProgress {
    FirmwareUpdateState state;
    uint32_t            bytesReceived;
    uint32_t            totalBytes;
    uint8_t             percent;
    bool                cancellable;
    FirmwareUpdateError lastError;
};

struct BootValidationReport {
    bool     pendingVerify;
    bool     validationCompleted;
    bool     validationPassed;
    bool     rollbackTriggered;
    bool     configOk;
    bool     halOk;
    bool     safetyOk;
    bool     pumpRelaySafeOff;
    bool     storageOk;
    bool     controlTaskHealthy;
    bool     watchdogHealthy;
    bool     heapSufficient;
    uint8_t  consecutiveBootFailures;
    char     detail[48];
};

struct RecoveryModeStatus {
    bool           active;
    RecoveryReason reason;
    bool           pumpInhibited;
    bool           optionalServicesDisabled;
    uint8_t        consecutiveBootFailures;
    char           detail[48];
};

struct FirmwareUpdateStatus {
    FirmwareUpdateState state;
    FirmwareUpdateError lastError;
    bool                dualSlotSupported;
    bool                rollbackSupported;
    bool                signedVerificationEnabled;
    bool                signingKeyConfigured;
    bool                pendingBootVerify;
    bool                recoveryActive;
    RecoveryReason      recoveryReason;
    char                runningSlot[12];
    char                targetSlot[12];
    uint32_t            slotCapacityBytes;
    uint32_t            minSecurityVersionFloor;
    uint32_t            bytesReceived;
    uint32_t            totalBytes;
    uint8_t             progressPercent;
    bool                cancellable;
    char                targetVersion[24];
    char                lastResultMessage[64];
};

}  // namespace ota
}  // namespace tankview

#endif  // TANKVIEW_FIRMWARE_UPDATE_TYPES_H
