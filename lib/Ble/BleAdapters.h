#ifndef TANKVIEW_BLE_ADAPTERS_H
#define TANKVIEW_BLE_ADAPTERS_H

#include <stddef.h>
#include <stdint.h>

#include "BleProtocol.h"
#include "BleSecurityManager.h"
#include "BleTypes.h"
#include "CommandGateway.h"
#include "DeviceIdentity.h"
#include "HalInterfaces.h"
#include "ProvisioningManager.h"
#include "ResourceManager.h"
#include "SensorConfigurationService.h"
#include "StorageManager.h"
#include "TelemetryService.h"
#include "WiFiManager.h"

namespace tankview {
namespace maintenance {
class PredictiveMaintenanceEngine;
}
namespace ota {
class FirmwareUpdateManager;
}
namespace ble {

// Authoritative service bundle passed into BLE adapters (zero state duplication!)
struct BleServiceDependencies {
    const hal::IClock*                     clock;
    const identity::DeviceIdentityService* identity;
    telemetry::TelemetryService*           telemetry;
    commands::CommandGateway*              commandGateway;
    config::SensorConfigurationService*    configService;
    storage::StorageManager*               storageManager;
    network::WiFiManager*                  wifiManager;
    provisioning::ProvisioningManager*        provisioningManager;
    resources::ResourceManager*               resourceManager;
    maintenance::PredictiveMaintenanceEngine* maintenanceEngine;
    ota::FirmwareUpdateManager*               firmwareUpdate;
};

// Encodes live, pump, prediction, safety, fault, network, config & diagnostics telemetry
// directly from TelemetryService snapshots. NEVER fabricates float-switch percentages!
class BleTelemetryAdapter {
public:
    explicit BleTelemetryAdapter(const BleServiceDependencies& deps) : deps_(deps) {}

    bool encodeDeviceInfo(uint16_t reqId, uint16_t seq, uint32_t capabilityFlags,
                          uint8_t supportedProfilesMask, BleLogicalMessage& outMsg) const;
    bool encodeLiveTelemetry(uint16_t seq, BleLogicalMessage& outMsg) const;
    bool encodePumpTelemetry(uint16_t seq, BleLogicalMessage& outMsg) const;
    bool encodePredictionTelemetry(uint16_t seq, BleLogicalMessage& outMsg) const;
    bool encodeSafetyTelemetry(uint16_t seq, BleLogicalMessage& outMsg) const;
    bool encodeFaultTelemetry(uint16_t seq, BleLogicalMessage& outMsg) const;
    bool encodeConfigEvent(uint16_t seq, BleLogicalMessage& outMsg) const;
    bool encodeNetworkTelemetry(uint16_t seq, BleLogicalMessage& outMsg) const;
    bool encodeDiagnosticsTelemetry(uint16_t seq, const BleDiagnosticsSnapshot& bleDiag,
                                    BleLogicalMessage& outMsg) const;
    BleErrorCode encodeMaintenanceSummary(uint16_t reqId, uint16_t seq,
                                          BleLogicalMessage& outMsg) const;
    BleErrorCode encodeFirmwareStatus(uint16_t reqId, uint16_t seq,
                                      BleLogicalMessage& outMsg) const;

private:
    const BleServiceDependencies& deps_;
};

// Routes ALL BLE pump/sensor/fault commands through authoritative CommandGateway (GSRC_BLE)
class BleCommandAdapter {
public:
    explicit BleCommandAdapter(const BleServiceDependencies& deps) : deps_(deps) {}

    BleErrorCode handleCommandRequest(const BleLogicalMessage& req, const BleSessionState& session,
                                      uint16_t seq, BleLogicalMessage& outRsp) const;
    bool encodeCommandResult(const commands::CommandResultRecord& rec, uint16_t reqId,
                             uint16_t seq, BleLogicalMessage& outMsg) const;

private:
    static auth::Permission requiredPermissionFor(commands::GatewayCommandType t);
    const BleServiceDependencies& deps_;
};

// Synchronizes configuration & calibration workflows with configRevision conflict detection
class BleConfigurationAdapter {
public:
    explicit BleConfigurationAdapter(const BleServiceDependencies& deps);

    BleErrorCode handleConfigGet(const BleLogicalMessage& req, uint16_t seq,
                                 BleLogicalMessage& outRsp) const;
    BleErrorCode handleConfigPatch(const BleLogicalMessage& req, uint16_t seq,
                                   BleLogicalMessage& outRsp) const;
    BleErrorCode handleCalibrationMessage(const BleLogicalMessage& req, uint16_t seq,
                                          BleLogicalMessage& outRsp);
    void cancelCalibrationOnDisconnect();
    bool isCalibrationActive() const { return calibActive_; }
    void tick();

private:
    const BleServiceDependencies& deps_;
    bool                          calibActive_;
    sensors::SensorType           calibSensor_;
    hal::TimeMs                   calibExpiresAtMs_;
    float                         calibRefEmpty_;
    float                         calibRefFull_;
    bool                          calibHasPreview_;
};

// Single-active bounded cursor historical transfer (paused/shed under ResourceManager pressure)
class BleDataTransferManager {
public:
    explicit BleDataTransferManager(const BleServiceDependencies& deps);

    BleErrorCode startTransfer(const BleLogicalMessage& req, uint16_t seq,
                               BleLogicalMessage& outFirstOrError);
    bool produceNextChunk(uint16_t seq, BleLogicalMessage& outChunk);
    void cancelTransfer(const char* reason = "cancelled");
    bool isActive() const { return active_; }
    void tick();

private:
    const BleServiceDependencies& deps_;
    bool        active_;
    uint16_t    transferId_;
    uint16_t    reqId_;
    uint8_t     recordType_;
    uint32_t    cursor_;
    uint16_t    maxRecords_;
    uint16_t    sentRecords_;
    uint16_t    chunkSeq_;
    hal::TimeMs lastActivityMs_;
};

// Secure BLE Wi-Fi provisioning reusing WiFiManager & ProvisioningManager (zero plaintext echo!)
class BleProvisioningAdapter {
public:
    explicit BleProvisioningAdapter(const BleServiceDependencies& deps) : deps_(deps) {}

    BleErrorCode handleWifiStatus(const BleLogicalMessage& req, uint16_t seq,
                                  BleLogicalMessage& outRsp) const;
    BleErrorCode handleWifiScan(const BleLogicalMessage& req, uint16_t seq,
                                BleLogicalMessage& outRsp) const;
    BleErrorCode handleWifiProvisionSet(const BleLogicalMessage& req, uint16_t seq,
                                        BleLogicalMessage& outRsp) const;
    BleErrorCode handleWifiProvisionCancel(const BleLogicalMessage& req, uint16_t seq,
                                           BleLogicalMessage& outRsp) const;

private:
    const BleServiceDependencies& deps_;
};

}  // namespace ble
}  // namespace tankview

#endif  // TANKVIEW_BLE_ADAPTERS_H
