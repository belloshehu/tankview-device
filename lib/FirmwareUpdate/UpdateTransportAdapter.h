#ifndef TANKVIEW_UPDATE_TRANSPORT_ADAPTER_H
#define TANKVIEW_UPDATE_TRANSPORT_ADAPTER_H

#include <stddef.h>
#include <stdint.h>

#include "FirmwareUpdateTypes.h"

namespace tankview {
namespace ota {

struct OtaPartitionInfo {
    bool     dualSlotSupported;
    bool     rollbackSupported;
    bool     pendingVerify;
    char     runningLabel[12];
    char     nextUpdateLabel[12];
    uint32_t nextUpdateSizeBytes;
};

// Hardware-abstracted inactive OTA partition adapter (ESP-IDF esp_ota_ops / host mock).
// Guarantees the running application slot is NEVER overwritten in place.
class IOtaPartitionAdapter {
public:
    virtual ~IOtaPartitionAdapter() = default;

    virtual OtaPartitionInfo queryPartitionInfo() const = 0;
    virtual bool beginUpdate(uint32_t expectedImageBytes) = 0;
    virtual bool writeChunk(const uint8_t* data, size_t len) = 0;
    virtual bool endUpdate() = 0;
    virtual void abortUpdate() = 0;
    virtual bool commitBootPartition() = 0;
    virtual bool markRunningAppValid() = 0;
    virtual bool markRunningAppInvalidAndRollback() = 0;
    virtual void requestReboot() = 0;
};

// Future Phase 19 Remote HTTPS OTA readiness contract (zero Firebase orchestration in Phase 17).
// Implementations MUST enforce TLS certificate verification and MUST NEVER auto-install from
// arbitrary untrusted URLs.
class IRemoteUpdateClient {
public:
    virtual ~IRemoteUpdateClient() = default;
    virtual bool isRemoteCheckSupported() const = 0;
    virtual bool checkLatestManifest(const char* releaseChannel,
                                     FirmwareReleaseManifest& outManifest) = 0;
    virtual bool reportUpdateStatus(FirmwareUpdateState state, FirmwareUpdateError err,
                                    const char* currentVersion) = 0;
};

}  // namespace ota
}  // namespace tankview

#endif  // TANKVIEW_UPDATE_TRANSPORT_ADAPTER_H
