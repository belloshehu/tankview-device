#ifndef TANKVIEW_FIRMWARE_UPDATE_MANAGER_H
#define TANKVIEW_FIRMWARE_UPDATE_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#include "BootValidationManager.h"
#include "ConfigurationMigrationManager.h"
#include "FirmwareManifestValidator.h"
#include "FirmwareRecoveryManager.h"
#include "FirmwareSignatureVerifier.h"
#include "FirmwareUpdateTypes.h"
#include "HalInterfaces.h"
#include "PhysicalAuthorizationService.h"
#include "SecurityAuditService.h"
#include "UpdateProgressManager.h"
#include "UpdateSafetyPolicy.h"
#include "UpdateTransportAdapter.h"

namespace tankview {
namespace ota {

struct FirmwareOpResult {
    bool                ok;
    FirmwareUpdateState state;
    FirmwareUpdateError error;
    const char*         detail;
};

// Single authoritative lifecycle owner for TankView 2.0 firmware updates (Phase 17 Sections 14-23).
// Runs entirely on Core 0 (NetworkTask + httpd streaming callback) with zero extra FreeRTOS tasks.
class FirmwareUpdateManager {
public:
    FirmwareUpdateManager(const hal::IClock& clock,
                          IOtaPartitionAdapter& partitionAdapter,
                          FirmwareManifestValidator& manifestValidator,
                          FirmwareSignatureVerifier& signatureVerifier,
                          UpdateSafetyPolicy& safetyPolicy,
                          BootValidationManager& bootValidator,
                          FirmwareRecoveryManager& recoveryManager,
                          auth::PhysicalAuthorizationService* physicalAuth = nullptr,
                          auth::SecurityAuditService* auditService = nullptr,
                          config::ConfigurationMigrationManager* configMigration = nullptr);

    void init(bool productionBuild);

    // Optional future Phase 19 remote OTA client attachment (unused in Phase 17).
    void attachRemoteClient(IRemoteUpdateClient* remoteClient) { remoteClient_ = remoteClient; }
    void setProgressCallback(UpdateProgressManager::ProgressCallback cb, void* ctx) {
        progress_.setCallback(cb, ctx);
    }

    // 1. Validate signed release manifest + physical authorization + safety/resource gate
    //    and prepare inactive OTA partition for streaming chunks.
    FirmwareOpResult beginLocalUpdate(const FirmwareReleaseManifest& manifest,
                                      const char* physicalChallenge,
                                      uint32_t actorUserId,
                                      const char* sourceIf,
                                      bool skipPhysicalAuthForTest = false);

    // 2. Stream fixed chunks (<= 2 KiB) into inactive OTA partition + incremental SHA-256.
    FirmwareOpResult writeChunk(const uint8_t* data, size_t len);

    // 3. Finalize partition write, verify SHA-256 digest + ECDSA P-256 manifest signature,
    //    capture pre-OTA config backup, and commit inactive slot (transitions to READY_TO_REBOOT).
    FirmwareOpResult finishAndVerify(uint32_t actorUserId, const char* sourceIf);

    // Safe cancellation ONLY prior to commit (READY_TO_REBOOT / REBOOTING cannot be cancelled).
    FirmwareOpResult cancelUpdate(const char* reason = "cancelled_by_admin");

    // Safe reboot into committed inactive OTA slot (only from READY_TO_REBOOT).
    FirmwareOpResult commitAndReboot(uint32_t actorUserId, const char* sourceIf);

    // Authorized manual rollback to previous validated slot when supported.
    FirmwareOpResult triggerAuthorizedRollback(uint32_t actorUserId, const char* sourceIf);

    // Periodic Core 0 tick: monitors upload idle timeout and evaluates post-boot validation.
    void tick(const BootHealthInputs& bootHealth);

    FirmwareUpdateStatus getStatus() const;
    FirmwareUpdateState getState() const { return state_; }
    const BootValidationReport& getBootReport() const { return bootValidator_.getReport(); }
    const RecoveryModeStatus& getRecoveryStatus() const { return recovery_.getStatus(); }
    const FirmwareReleaseManifest& getActiveManifest() const { return activeManifest_; }

private:
    void failAndAbort(FirmwareUpdateError err, const char* msg, uint32_t actorUserId,
                      const char* sourceIf);
    void setMessage(const char* msg);

    const hal::IClock&                     clock_;
    IOtaPartitionAdapter&                  partition_;
    FirmwareManifestValidator&             manifestValidator_;
    FirmwareSignatureVerifier&             verifier_;
    UpdateSafetyPolicy&                    safetyPolicy_;
    BootValidationManager&                 bootValidator_;
    FirmwareRecoveryManager&               recovery_;
    auth::PhysicalAuthorizationService*    physicalAuth_;
    auth::SecurityAuditService*            audit_;
    config::ConfigurationMigrationManager* configMigration_;
    IRemoteUpdateClient*                   remoteClient_;

    UpdateProgressManager                  progress_;
    bool                                   productionBuild_;
    FirmwareUpdateState                    state_;
    FirmwareUpdateError                    lastError_;
    FirmwareReleaseManifest                activeManifest_;
    uint32_t                               bytesReceived_;
    hal::TimeMs                            lastChunkMs_;
    char                                   lastResultMsg_[64];
};

}  // namespace ota
}  // namespace tankview

#endif  // TANKVIEW_FIRMWARE_UPDATE_MANAGER_H
