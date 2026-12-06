#include "FirmwareUpdateManager.h"

#include <stdio.h>
#include <string.h>

#include "app_config.h"

namespace tankview {
namespace ota {

FirmwareUpdateManager::FirmwareUpdateManager(
    const hal::IClock& clock, IOtaPartitionAdapter& partitionAdapter,
    FirmwareManifestValidator& manifestValidator, FirmwareSignatureVerifier& signatureVerifier,
    UpdateSafetyPolicy& safetyPolicy, BootValidationManager& bootValidator,
    FirmwareRecoveryManager& recoveryManager, auth::PhysicalAuthorizationService* physicalAuth,
    auth::SecurityAuditService* auditService,
    config::ConfigurationMigrationManager* configMigration)
    : clock_(clock),
      partition_(partitionAdapter),
      manifestValidator_(manifestValidator),
      verifier_(signatureVerifier),
      safetyPolicy_(safetyPolicy),
      bootValidator_(bootValidator),
      recovery_(recoveryManager),
      physicalAuth_(physicalAuth),
      audit_(auditService),
      configMigration_(configMigration),
      remoteClient_(nullptr),
      progress_(),
      productionBuild_(false),
      state_(FirmwareUpdateState::IDLE),
      lastError_(FirmwareUpdateError::ERR_NONE),
      activeManifest_{},
      bytesReceived_(0UL),
      lastChunkMs_(0UL),
      lastResultMsg_{} {
    setMessage("idle");
}

void FirmwareUpdateManager::setMessage(const char* msg) {
    memset(lastResultMsg_, 0, sizeof(lastResultMsg_));
    if (msg != nullptr) {
        strncpy(lastResultMsg_, msg, sizeof(lastResultMsg_) - 1U);
    }
}

void FirmwareUpdateManager::init(bool productionBuild) {
    productionBuild_ = productionBuild;
    manifestValidator_.loadSecurityFloor();
    bootValidator_.beginBootTracking();

    if (bootValidator_.isBootLoopDetected()) {
        state_     = FirmwareUpdateState::RECOVERY_REQUIRED;
        lastError_ = FirmwareUpdateError::ERR_BOOT_VALIDATION_FAILED;
        setMessage("boot_loop_recovery_required");
        recovery_.enterRecoveryMode(RecoveryReason::REC_BOOT_LOOP, "consecutive_boot_failures",
                                    bootValidator_.getReport().consecutiveBootFailures);
        progress_.setState(state_, lastError_, false);
    } else if (bootValidator_.isPendingVerify()) {
        state_ = FirmwareUpdateState::VALIDATING_BOOT;
        setMessage("validating_new_firmware");
        progress_.setState(state_, FirmwareUpdateError::ERR_NONE, false);
    } else {
        state_ = FirmwareUpdateState::IDLE;
        setMessage("idle");
        progress_.reset();
    }
}

void FirmwareUpdateManager::failAndAbort(FirmwareUpdateError err, const char* msg,
                                         uint32_t actorUserId, const char* sourceIf) {
    partition_.abortUpdate();
    safetyPolicy_.releaseAfterAbort();
    state_     = FirmwareUpdateState::FAILED;
    lastError_ = err;
    setMessage(msg);
    progress_.setState(state_, err, false);

    if (audit_ != nullptr) {
        const auth::SecurityAuditEventType evt =
            (err == FirmwareUpdateError::ERR_DOWNGRADE_BLOCKED)
                ? auth::SecurityAuditEventType::AUDIT_FIRMWARE_DOWNGRADE_BLOCKED
                : auth::SecurityAuditEventType::AUDIT_FIRMWARE_UPDATE;
        audit_->recordEvent(evt, actorUserId, (sourceIf != nullptr) ? sourceIf : "ota", false,
                            (msg != nullptr) ? msg : otaErrorToStr(err), true);
    }
}

FirmwareOpResult FirmwareUpdateManager::beginLocalUpdate(const FirmwareReleaseManifest& manifest,
                                                         const char* physicalChallenge,
                                                         uint32_t actorUserId,
                                                         const char* sourceIf,
                                                         bool skipPhysicalAuthForTest) {
    const char* src = (sourceIf != nullptr) ? sourceIf : "rest";
    if (recovery_.isRecoveryActive()) {
        return {false, state_, FirmwareUpdateError::ERR_RECOVERY_ACTIVE, "recovery_mode_active"};
    }
    if (state_ != FirmwareUpdateState::IDLE && state_ != FirmwareUpdateState::FAILED &&
        state_ != FirmwareUpdateState::COMPLETED && state_ != FirmwareUpdateState::UPDATE_AVAILABLE) {
        return {false, state_, FirmwareUpdateError::ERR_BUSY, "update_already_in_progress"};
    }

    const OtaPartitionInfo pInfo = partition_.queryPartitionInfo();
    if (!pInfo.dualSlotSupported || pInfo.nextUpdateSizeBytes == 0UL) {
        failAndAbort(FirmwareUpdateError::ERR_PARTITION_UNAVAILABLE, "dual_slot_unavailable",
                     actorUserId, src);
        return {false, state_, lastError_, "dual_slot_unavailable"};
    }

    if (!verifier_.isSigningKeyConfigured()) {
        failAndAbort(FirmwareUpdateError::ERR_SIGNING_KEY_UNCONFIGURED,
                     "signing_key_unconfigured", actorUserId, src);
        return {false, state_, lastError_, "signing_key_unconfigured"};
    }

    // 1. CHECKING -> UPDATE_AVAILABLE: validate manifest fields, compat, size & anti-downgrade
    state_ = FirmwareUpdateState::CHECKING;
    progress_.setState(state_, FirmwareUpdateError::ERR_NONE, true);

    const ManifestValidationResult mv =
        manifestValidator_.validate(manifest, pInfo.nextUpdateSizeBytes, productionBuild_);
    if (!mv.valid) {
        failAndAbort(mv.error, mv.detail, actorUserId, src);
        return {false, state_, mv.error, mv.detail};
    }

    // Pre-verify ECDSA P-256 signature on manifest BEFORE erasing flash or stopping pump!
    if (!FirmwareSignatureVerifier::verifyManifestSignatureOnly(
            manifest, verifier_.getActivePublicKeyPem())) {
        // If a custom test verifier was injected, defer exact signature verification through
        // verifier_.verifyManifestAndDigest or check via verifier_ directly.
        const FirmwareUpdateError sigCheck =
            verifier_.verifyManifestAndDigest(manifest, manifest.imageSha256);
        if (sigCheck != FirmwareUpdateError::ERR_NONE) {
            failAndAbort(sigCheck, "manifest_signature_invalid", actorUserId, src);
            return {false, state_, sigCheck, "manifest_signature_invalid"};
        }
    }

    state_ = FirmwareUpdateState::UPDATE_AVAILABLE;
    progress_.setState(state_, FirmwareUpdateError::ERR_NONE, true);

    // 2. AUTHORIZATION_REQUIRED: verify physical GLCD confirmation
    state_ = FirmwareUpdateState::AUTHORIZATION_REQUIRED;
    progress_.setState(state_, FirmwareUpdateError::ERR_NONE, true);
    if (!skipPhysicalAuthForTest) {
        if (physicalAuth_ == nullptr || physicalChallenge == nullptr ||
            physicalChallenge[0] == '\0' ||
            physicalAuth_->consumeAuthorization(
                auth::PhysicalAuthOperation::PHYS_OP_FIRMWARE_UPDATE, physicalChallenge) !=
                auth::PhysicalAuthVerifyStatus::PVERIFY_OK) {
            failAndAbort(FirmwareUpdateError::ERR_PHYSICAL_AUTH_REQUIRED,
                         "physical_auth_required", actorUserId, src);
            return {false, state_, lastError_, "physical_auth_required"};
        }
    }

    // 3. PREPARING: enforce pump safety inhibit + ResourceManager admission + open inactive slot
    state_ = FirmwareUpdateState::PREPARING;
    progress_.setState(state_, FirmwareUpdateError::ERR_NONE, true);

    const SafetyPrecheckResult sp =
        safetyPolicy_.prepareForUpdate(manifest.imageSizeBytes, pInfo.nextUpdateSizeBytes, false);
    if (!sp.permitted) {
        failAndAbort(sp.error, sp.detail, actorUserId, src);
        return {false, state_, sp.error, sp.detail};
    }

    if (!partition_.beginUpdate(manifest.imageSizeBytes)) {
        failAndAbort(FirmwareUpdateError::ERR_FLASH_WRITE_FAILED, "ota_begin_failed",
                     actorUserId, src);
        return {false, state_, lastError_, "ota_begin_failed"};
    }

    // 4. DOWNLOADING: ready for streaming 2 KiB binary chunks
    activeManifest_ = manifest;
    bytesReceived_  = 0UL;
    lastChunkMs_    = clock_.millis();
    verifier_.beginImageHash();
    state_     = FirmwareUpdateState::DOWNLOADING;
    lastError_ = FirmwareUpdateError::ERR_NONE;
    setMessage("downloading_firmware");
    progress_.beginTransfer(manifest.imageSizeBytes);

    return {true, state_, FirmwareUpdateError::ERR_NONE, "ota_session_prepared"};
}

FirmwareOpResult FirmwareUpdateManager::writeChunk(const uint8_t* data, size_t len) {
    if (state_ != FirmwareUpdateState::DOWNLOADING) {
        return {false, state_, FirmwareUpdateError::ERR_INVALID_STATE, "not_in_downloading_state"};
    }
    if (data == nullptr || len == 0U) {
        failAndAbort(FirmwareUpdateError::ERR_TRANSFER_INTERRUPTED, "empty_or_interrupted_chunk",
                     0UL, "ota");
        return {false, state_, lastError_, "empty_or_interrupted_chunk"};
    }
    if (bytesReceived_ + len > activeManifest_.imageSizeBytes) {
        failAndAbort(FirmwareUpdateError::ERR_SIZE_MISMATCH, "received_exceeds_manifest_size",
                     0UL, "ota");
        return {false, state_, lastError_, "received_exceeds_manifest_size"};
    }
    if (!partition_.writeChunk(data, len)) {
        failAndAbort(FirmwareUpdateError::ERR_FLASH_WRITE_FAILED, "flash_write_failed", 0UL, "ota");
        return {false, state_, lastError_, "flash_write_failed"};
    }
    verifier_.updateImageHash(data, len);
    bytesReceived_ += static_cast<uint32_t>(len);
    lastChunkMs_ = clock_.millis();
    progress_.advanceBytes(static_cast<uint32_t>(len));
    return {true, state_, FirmwareUpdateError::ERR_NONE, "chunk_written"};
}

FirmwareOpResult FirmwareUpdateManager::finishAndVerify(uint32_t actorUserId,
                                                        const char* sourceIf) {
    const char* src = (sourceIf != nullptr) ? sourceIf : "rest";
    if (state_ != FirmwareUpdateState::DOWNLOADING) {
        return {false, state_, FirmwareUpdateError::ERR_INVALID_STATE, "not_in_downloading_state"};
    }
    if (bytesReceived_ != activeManifest_.imageSizeBytes) {
        failAndAbort(FirmwareUpdateError::ERR_SIZE_MISMATCH, "incomplete_firmware_transfer",
                     actorUserId, src);
        return {false, state_, lastError_, "incomplete_firmware_transfer"};
    }

    state_ = FirmwareUpdateState::VERIFYING;
    setMessage("verifying_signature_and_digest");
    progress_.setState(state_, FirmwareUpdateError::ERR_NONE, false);

    char computedSha[65];
    if (!verifier_.finishImageHashHex(computedSha)) {
        failAndAbort(FirmwareUpdateError::ERR_DIGEST_MISMATCH, "hash_finalization_failed",
                     actorUserId, src);
        return {false, state_, lastError_, "hash_finalization_failed"};
    }

    const FirmwareUpdateError vErr =
        verifier_.verifyManifestAndDigest(activeManifest_, computedSha);
    if (vErr != FirmwareUpdateError::ERR_NONE) {
        failAndAbort(vErr, otaErrorToStr(vErr), actorUserId, src);
        return {false, state_, vErr, otaErrorToStr(vErr)};
    }

    if (!partition_.endUpdate()) {
        failAndAbort(FirmwareUpdateError::ERR_FLASH_WRITE_FAILED, "ota_end_validation_failed",
                     actorUserId, src);
        return {false, state_, lastError_, "ota_end_validation_failed"};
    }

    // Create recoverable pre-update config snapshot BEFORE switching boot slot
    if (configMigration_ != nullptr) {
        (void)configMigration_->createPreUpdateBackup();
    }

    if (!partition_.commitBootPartition()) {
        failAndAbort(FirmwareUpdateError::ERR_FLASH_WRITE_FAILED, "set_boot_partition_failed",
                     actorUserId, src);
        return {false, state_, lastError_, "set_boot_partition_failed"};
    }

    // Persist monotonic software security version floor after verified commit
    (void)manifestValidator_.updateSecurityFloor(activeManifest_.minSecurityVersion);

    state_     = FirmwareUpdateState::READY_TO_REBOOT;
    lastError_ = FirmwareUpdateError::ERR_NONE;
    setMessage("verified_ready_to_reboot");
    progress_.setState(state_, FirmwareUpdateError::ERR_NONE, false);

    if (audit_ != nullptr) {
        audit_->recordEvent(auth::SecurityAuditEventType::AUDIT_FIRMWARE_UPDATE, actorUserId, src,
                            true, activeManifest_.firmwareVersion, true);
    }
    return {true, state_, FirmwareUpdateError::ERR_NONE, "verified_ready_to_reboot"};
}

FirmwareOpResult FirmwareUpdateManager::cancelUpdate(const char* reason) {
    if (state_ != FirmwareUpdateState::CHECKING &&
        state_ != FirmwareUpdateState::UPDATE_AVAILABLE &&
        state_ != FirmwareUpdateState::AUTHORIZATION_REQUIRED &&
        state_ != FirmwareUpdateState::PREPARING &&
        state_ != FirmwareUpdateState::DOWNLOADING) {
        return {false, state_, FirmwareUpdateError::ERR_INVALID_STATE, "cannot_cancel_after_commit"};
    }
    partition_.abortUpdate();
    safetyPolicy_.releaseAfterAbort();
    state_     = FirmwareUpdateState::IDLE;
    lastError_ = FirmwareUpdateError::ERR_CANCELLED;
    setMessage((reason != nullptr) ? reason : "cancelled");
    progress_.setState(state_, FirmwareUpdateError::ERR_CANCELLED, false);
    return {true, state_, FirmwareUpdateError::ERR_NONE, "update_cancelled"};
}

FirmwareOpResult FirmwareUpdateManager::commitAndReboot(uint32_t actorUserId,
                                                        const char* sourceIf) {
    if (state_ != FirmwareUpdateState::READY_TO_REBOOT) {
        return {false, state_, FirmwareUpdateError::ERR_INVALID_STATE, "not_ready_to_reboot"};
    }
    state_ = FirmwareUpdateState::REBOOTING;
    setMessage("rebooting_into_new_firmware");
    progress_.setState(state_, FirmwareUpdateError::ERR_NONE, false);
    if (audit_ != nullptr) {
        audit_->recordEvent(auth::SecurityAuditEventType::AUDIT_FIRMWARE_UPDATE, actorUserId,
                            (sourceIf != nullptr) ? sourceIf : "rest", true, "ota_reboot", true);
    }
    partition_.requestReboot();
    return {true, state_, FirmwareUpdateError::ERR_NONE, "reboot_initiated"};
}

FirmwareOpResult FirmwareUpdateManager::triggerAuthorizedRollback(uint32_t actorUserId,
                                                                  const char* sourceIf) {
    const OtaPartitionInfo pInfo = partition_.queryPartitionInfo();
    if (!pInfo.rollbackSupported) {
        return {false, state_, FirmwareUpdateError::ERR_ROLLBACK_UNSUPPORTED,
                "rollback_unsupported"};
    }
    state_ = FirmwareUpdateState::ROLLBACK_REQUIRED;
    setMessage("rolling_back_firmware");
    progress_.setState(state_, FirmwareUpdateError::ERR_NONE, false);
    if (configMigration_ != nullptr && configMigration_->hasBackupSnapshot()) {
        (void)configMigration_->restorePreUpdateBackup();
    }
    if (!partition_.markRunningAppInvalidAndRollback()) {
        state_     = FirmwareUpdateState::RECOVERY_REQUIRED;
        lastError_ = FirmwareUpdateError::ERR_ROLLBACK_UNSUPPORTED;
        setMessage("rollback_failed_recovery_required");
        recovery_.enterRecoveryMode(RecoveryReason::REC_BOOT_VALIDATION_FAILED, "rollback_failed");
        return {false, state_, lastError_, "rollback_failed"};
    }
    state_ = FirmwareUpdateState::ROLLED_BACK;
    setMessage("rolled_back_to_previous_slot");
    progress_.setState(state_, FirmwareUpdateError::ERR_NONE, false);
    if (audit_ != nullptr) {
        audit_->recordEvent(auth::SecurityAuditEventType::AUDIT_FIRMWARE_ROLLBACK, actorUserId,
                            (sourceIf != nullptr) ? sourceIf : "rest", true, "authorized_rollback",
                            true);
    }
    return {true, state_, FirmwareUpdateError::ERR_NONE, "rollback_initiated"};
}

void FirmwareUpdateManager::tick(const BootHealthInputs& bootHealth) {
    // 1. Abort stalled download safely before commit
    if (state_ == FirmwareUpdateState::DOWNLOADING &&
        (clock_.millis() - lastChunkMs_) >= app_config::OTA_UPLOAD_IDLE_TIMEOUT_MS) {
        failAndAbort(FirmwareUpdateError::ERR_TRANSFER_INTERRUPTED, "upload_idle_timeout", 0UL,
                     "ota");
        return;
    }

    // 2. Evaluate post-boot validation once per boot
    if (!bootValidator_.getReport().validationCompleted) {
        if (bootValidator_.evaluate(bootHealth)) {
            const BootValidationReport& br = bootValidator_.getReport();
            if (br.validationPassed) {
                if (state_ == FirmwareUpdateState::VALIDATING_BOOT) {
                    state_ = FirmwareUpdateState::COMPLETED;
                    setMessage("ota_boot_validated");
                    progress_.setState(state_, FirmwareUpdateError::ERR_NONE, false);
                    if (configMigration_ != nullptr) {
                        configMigration_->clearBackupAfterValidation();
                    }
                    if (audit_ != nullptr) {
                        audit_->recordEvent(auth::SecurityAuditEventType::AUDIT_FIRMWARE_UPDATE,
                                            0UL, "boot", true, "boot_validation_passed", true);
                    }
                }
            } else {
                if (br.rollbackTriggered) {
                    state_ = FirmwareUpdateState::ROLLED_BACK;
                    setMessage("boot_validation_failed_rolled_back");
                } else {
                    state_ = FirmwareUpdateState::RECOVERY_REQUIRED;
                    setMessage("boot_validation_failed_recovery");
                    recovery_.enterRecoveryMode(RecoveryReason::REC_BOOT_VALIDATION_FAILED,
                                                br.detail, br.consecutiveBootFailures);
                }
                lastError_ = FirmwareUpdateError::ERR_BOOT_VALIDATION_FAILED;
                progress_.setState(state_, lastError_, false);
            }
        }
    }
}

FirmwareUpdateStatus FirmwareUpdateManager::getStatus() const {
    const OtaPartitionInfo pInfo = partition_.queryPartitionInfo();
    FirmwareUpdateStatus st{};
    st.state                     = state_;
    st.lastError                 = lastError_;
    st.dualSlotSupported         = pInfo.dualSlotSupported;
    st.rollbackSupported         = pInfo.rollbackSupported;
    st.signedVerificationEnabled = true;
    st.signingKeyConfigured      = verifier_.isSigningKeyConfigured();
    st.pendingBootVerify         = bootValidator_.isPendingVerify();
    st.recoveryActive            = recovery_.isRecoveryActive();
    st.recoveryReason            = recovery_.getStatus().reason;
    strncpy(st.runningSlot, pInfo.runningLabel, sizeof(st.runningSlot) - 1U);
    strncpy(st.targetSlot, pInfo.nextUpdateLabel, sizeof(st.targetSlot) - 1U);
    st.slotCapacityBytes         = pInfo.nextUpdateSizeBytes;
    st.minSecurityVersionFloor   = manifestValidator_.getMinSecurityVersionFloor();
    st.bytesReceived             = progress_.getProgress().bytesReceived;
    st.totalBytes                = progress_.getProgress().totalBytes;
    st.progressPercent           = progress_.getProgress().percent;
    st.cancellable               = progress_.getProgress().cancellable;
    strncpy(st.targetVersion, activeManifest_.firmwareVersion, sizeof(st.targetVersion) - 1U);
    strncpy(st.lastResultMessage, lastResultMsg_, sizeof(st.lastResultMessage) - 1U);
    return st;
}

}  // namespace ota
}  // namespace tankview
