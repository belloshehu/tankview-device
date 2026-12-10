#include "BootValidationManager.h"

#include <stdio.h>
#include <string.h>

#include "app_config.h"

namespace tankview {
namespace ota {

BootValidationManager::BootValidationManager(IOtaPartitionAdapter& partitionAdapter,
                                             storage::IKeyValueStore* kv)
    : partition_(partitionAdapter),
      kv_(kv),
      report_{},
      bootLoopDetected_(false),
      trackingStarted_(false) {}

void BootValidationManager::beginBootTracking() {
    if (trackingStarted_) {
        return;
    }
    trackingStarted_ = true;

    const OtaPartitionInfo pInfo = partition_.queryPartitionInfo();
    report_.pendingVerify = pInfo.pendingVerify;

    uint32_t fails = 0UL;
    if (kv_ != nullptr && kv_->isInitialized()) {
        (void)kv_->getUInt32(kOtaNamespace, kKeyBootFailCount, fails);
        ++fails;
        (void)kv_->putUInt32(kOtaNamespace, kKeyBootFailCount, fails);
    }
    report_.consecutiveBootFailures = (fails > 255UL) ? 255U : static_cast<uint8_t>(fails);
    bootLoopDetected_               = (fails >= app_config::OTA_MAX_CONSECUTIVE_BOOT_FAILS);

    if (bootLoopDetected_) {
        strncpy(report_.detail, "consecutive_boot_loop_detected", sizeof(report_.detail) - 1U);
    } else if (report_.pendingVerify) {
        strncpy(report_.detail, "awaiting_post_ota_validation", sizeof(report_.detail) - 1U);
    } else {
        strncpy(report_.detail, "normal_boot", sizeof(report_.detail) - 1U);
    }
}

void BootValidationManager::clearBootFailureCounter() {
    report_.consecutiveBootFailures = 0U;
    bootLoopDetected_               = false;
    if (kv_ != nullptr && kv_->isInitialized()) {
        (void)kv_->putUInt32(kOtaNamespace, kKeyBootFailCount, 0UL);
    }
}

bool BootValidationManager::evaluate(const BootHealthInputs& in) {
    if (report_.validationCompleted) {
        return true;
    }

    report_.configOk           = in.configLoadedOk;
    report_.halOk              = in.halInitializedOk;
    report_.safetyOk           = in.safetyInitializedOk && in.pumpControllerOk;
    report_.pumpRelaySafeOff   = in.pumpRelaySafeOff;
    report_.storageOk          = in.storageCompatibleOk;
    report_.controlTaskHealthy = in.controlTaskHealthy;
    report_.watchdogHealthy    = in.watchdogHealthy;
    report_.heapSufficient     = (in.freeHeapBytes >= app_config::OTA_MIN_FREE_HEAP_BYTES);

    // Critical failure checks (offline-capable; never requires Wi-Fi/internet or pump energization)
    const bool criticalOk = in.configLoadedOk && in.halInitializedOk && in.safetyInitializedOk &&
                            in.pumpControllerOk && in.pumpRelaySafeOff && in.storageCompatibleOk &&
                            in.controlTaskHealthy && in.watchdogHealthy;

    // Immediate rollback if pending OTA image fails critical subsystems
    if (report_.pendingVerify && (!criticalOk || !report_.heapSufficient)) {
        report_.validationCompleted = true;
        report_.validationPassed    = false;
        strncpy(report_.detail,
                !in.pumpRelaySafeOff
                    ? "relay_not_safe_off"
                    : !in.configLoadedOk
                          ? "config_load_failed"
                          : !in.storageCompatibleOk
                                ? "storage_incompatible"
                                : !report_.heapSufficient ? "insufficient_heap"
                                                          : "critical_subsystem_failed",
                sizeof(report_.detail) - 1U);
        report_.rollbackTriggered = partition_.markRunningAppInvalidAndRollback();
        return true;
    }

    // Wait for stability window before confirming boot & clearing boot failure counter
    if (in.uptimeMs < app_config::OTA_BOOT_VALIDATE_WINDOW_MS) {
        return false;
    }

    if (criticalOk && !bootLoopDetected_) {
        if (report_.pendingVerify) {
            if (partition_.markRunningAppValid()) {
                report_.pendingVerify       = false;
                report_.validationCompleted = true;
                report_.validationPassed    = true;
                clearBootFailureCounter();
                strncpy(report_.detail, "ota_boot_confirmed_valid", sizeof(report_.detail) - 1U);
                return true;
            }
            report_.validationCompleted = true;
            report_.validationPassed    = false;
            strncpy(report_.detail, "mark_app_valid_failed", sizeof(report_.detail) - 1U);
            return true;
        }
        // Normal non-OTA boot survived stability window -> clear crash-loop counter
        report_.validationCompleted = true;
        report_.validationPassed    = true;
        clearBootFailureCounter();
        strncpy(report_.detail, "boot_healthy", sizeof(report_.detail) - 1U);
        return true;
    }

    report_.validationCompleted = true;
    report_.validationPassed    = false;
    strncpy(report_.detail, "boot_validation_failed", sizeof(report_.detail) - 1U);
    return true;
}

}  // namespace ota
}  // namespace tankview
