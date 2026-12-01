#ifndef TANKVIEW_NIMBLE_TRANSPORT_H
#define TANKVIEW_NIMBLE_TRANSPORT_H

#include "IBleTransport.h"
#include "feature_config.h"

namespace tankview {
namespace ble {

// Concrete ESP32 transport wrapping h2zero/NimBLE-Arduino @ 1.4.3.
// - Compiles cleanly to a no-op stub when ENABLE_BLE == 0 or in host [env:native] tests.
// - Releases Classic BT controller RAM on boot (esp_bt_controller_mem_release).
// - Enforces LE Secure Connections + MITM 6-digit passkey pairing (NO Just Works for control).
// - NimBLE callbacks perform bounded handoff only (never block or touch Core 1!).
class NimBleTransport : public IBleTransport {
public:
    NimBleTransport();
    ~NimBleTransport() override;

    bool init(const char* advertisingName, const BleDeviceInfoPayload& devInfo,
              IBleTransportCallbacks* callbacks) override;
    void shutdown() override;

    bool startAdvertising(const char* advertisingName, uint16_t minIntervalUnits,
                          uint16_t maxIntervalUnits, uint32_t capabilityFlags,
                          bool pairingAvailable) override;
    void stopAdvertising() override;

    void disconnectClient(uint16_t connHandle) override;
    bool sendFrame(uint16_t connHandle, BleChannel channel, bool indicate, const uint8_t* data,
                   size_t len) override;
    bool removeBond(const uint8_t peerAddr[6], uint8_t addrType) override;
    void clearAllBonds() override;

private:
    IBleTransportCallbacks* callbacks_;
    bool                    initialized_;
#if defined(ARDUINO) && ENABLE_BLE
    void*                   serverPtr_;
    void*                   chrTelemetryNotify_;
    void*                   chrEventIndicate_;
    void*                   chrControlResultInd_;
    void*                   chrHistoryData_;
    void*                   chrSecurityRspInd_;
#endif
};

}  // namespace ble
}  // namespace tankview

#endif  // TANKVIEW_NIMBLE_TRANSPORT_H
