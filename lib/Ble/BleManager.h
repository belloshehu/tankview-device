#ifndef TANKVIEW_BLE_MANAGER_H
#define TANKVIEW_BLE_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#include "BleAdapters.h"
#include "BleProtocol.h"
#include "BleResourcePolicy.h"
#include "BleSecurityManager.h"
#include "BleTypes.h"
#include "IBleTransport.h"
#include "app_config.h"

namespace tankview {
namespace ble {

struct BleOutboundItem {
    bool             inUse;
    BleQueuePriority priority;
    BleChannel       channel;
    bool             indicate;
    BleLogicalMessage msg;
};

struct BleInboundEvent {
    bool       inUse;
    uint16_t   connHandle;
    BleChannel channel;
    uint16_t   len;
    uint8_t    data[app_config::BLE_PREFERRED_ATT_MTU];
};

// Central Phase 15 BLE lifecycle, connection, security, protocol & flow-control owner.
// - Runs inside existing Core 0 NetworkTask via tick() — ZERO new FreeRTOS tasks!
// - Callbacks only enqueue bounded events; never execute hardware or PBKDF2 work in BLE ISR/host callbacks.
// - Reuses authoritative TelemetryService, CommandGateway, SensorConfigurationService,
//   AuthenticationManager, ProvisioningManager, and ResourceManager.
class BleManager : public IBleTransportCallbacks {
public:
    BleManager(const BleServiceDependencies& deps, IBleTransport& transport,
               auth::AuthenticationManager* authManager,
               auth::PhysicalAuthorizationService* physicalAuth,
               auth::SecurityAuditService* auditService);

    bool init(bool startAdv = true);
    void shutdown();
    void setEnabled(bool enabled);
    void tick();

    // Advertising & pairing controls (used by GLCD Bluetooth menu & ApplicationCoordinator)
    bool startAdvertising();
    void stopAdvertising();
    bool openPhysicalPairingWindow(uint32_t ttlSec = app_config::BLE_PAIRING_WINDOW_SEC);
    void closePhysicalPairingWindow();
    void disconnectActiveClient();
    BleErrorCode revokeTrustedDevice(size_t index, bool authorized);
    BleErrorCode clearAllTrustedDevices(bool physicalAuthorized);

    // Push asynchronous command execution result back to connected BLE client
    void notifyCommandResult(const commands::CommandResultRecord& rec);

    // IBleTransportCallbacks (bounded callback-to-queue handoff)
    void onTransportConnect(uint16_t connHandle, const uint8_t peerAddr[6],
                            uint8_t addrType) override;
    void onTransportDisconnect(uint16_t connHandle, int reason) override;
    void onTransportMtuChanged(uint16_t connHandle, uint16_t newMtu) override;
    void onTransportAuthComplete(uint16_t connHandle, const uint8_t peerAddr[6], uint8_t addrType,
                                 bool encrypted, bool leSecureConnections, bool bonded) override;
    uint32_t onTransportPasskeyRequest() override;
    void onTransportWrite(uint16_t connHandle, BleChannel channel, const uint8_t* data,
                          size_t len) override;

    // Read-only introspection for GLCD, REST /system/resources, and tests
    BleLifecycleState getState() const { return state_; }
    BleDiagnosticsSnapshot getDiagnostics() const;
    const BleSecurityManager& getSecurity() const { return security_; }
    const BleBondRecord* getTrustedDevice(size_t idx) const { return security_.getBondAt(idx); }
    uint32_t getActivePasskeyForGlcd() const { return security_.getCurrentPasskey(); }
    bool isCalibrationActive() const { return configAdapter_.isCalibrationActive(); }

private:
    bool enqueueOutbound(BleQueuePriority prio, BleChannel channel, bool indicate,
                         const BleLogicalMessage& msg);
    void flushOneOutbound();
    void processInboundQueue();
    void handleLogicalMessage(uint16_t connHandle, BleChannel channel,
                              const BleLogicalMessage& msg);
    void sendError(BleChannel channel, uint16_t reqId, BleErrorCode code,
                   const char* detail = nullptr);
    void schedulePeriodicTelemetry(hal::TimeMs nowMs);
    void updateCapabilityFlags();

    BleServiceDependencies  deps_;
    IBleTransport&          transport_;
    BleSecurityManager      security_;
    BleResourcePolicy       resourcePolicy_;
    BleTelemetryAdapter     telemetryAdapter_;
    BleCommandAdapter       commandAdapter_;
    BleConfigurationAdapter configAdapter_;
    BleDataTransferManager  historyManager_;
    BleProvisioningAdapter  provAdapter_;
    BleReassembler          reassembler_;

    BleLifecycleState       state_;
    bool                    enabled_;
    bool                    initialized_;
    bool                    advertising_;
    bool                    connected_;
    uint16_t                connHandle_;
    uint16_t                negotiatedMtu_;
    uint16_t                subMask_;
    uint16_t                nextMsgId_;
    uint16_t                nextSeq_;
    uint32_t                capabilityFlags_;
    uint8_t                 supportedProfilesMask_;
    char                    advName_[24];

    hal::TimeMs             lastLiveTeleMs_;
    hal::TimeMs             lastPredTeleMs_;
    hal::TimeMs             lastDiagTeleMs_;
    uint32_t                lastSnapRev_;
    uint32_t                lastConfigRev_;
    uint32_t                lastFaultCount_;

    BleInboundEvent         inbound_[app_config::BLE_INBOUND_QUEUE_CAPACITY];
    BleOutboundItem         outbound_[app_config::BLE_OUTBOUND_QUEUE_CAPACITY];

    uint32_t                rxFrames_;
    uint32_t                txFrames_;
    uint32_t                rxErrors_;
    uint32_t                txDropped_;
    uint32_t                rejectedConnections_;
    uint32_t                disconnectCount_;
};

}  // namespace ble
}  // namespace tankview

#endif  // TANKVIEW_BLE_MANAGER_H
