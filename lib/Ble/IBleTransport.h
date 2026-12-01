#ifndef TANKVIEW_I_BLE_TRANSPORT_H
#define TANKVIEW_I_BLE_TRANSPORT_H

#include <stddef.h>
#include <stdint.h>

#include "BleTypes.h"

namespace tankview {
namespace ble {

class IBleTransportCallbacks {
public:
    virtual ~IBleTransportCallbacks() = default;

    virtual void onTransportConnect(uint16_t connHandle, const uint8_t peerAddr[6],
                                    uint8_t addrType) = 0;
    virtual void onTransportDisconnect(uint16_t connHandle, int reason) = 0;
    virtual void onTransportMtuChanged(uint16_t connHandle, uint16_t newMtu) = 0;
    virtual void onTransportAuthComplete(uint16_t connHandle, const uint8_t peerAddr[6],
                                         uint8_t addrType, bool encrypted,
                                         bool leSecureConnections, bool bonded) = 0;
    virtual uint32_t onTransportPasskeyRequest() = 0;
    virtual void onTransportWrite(uint16_t connHandle, BleChannel channel, const uint8_t* data,
                                  size_t len) = 0;
};

struct BleDeviceInfoPayload {
    char     manufacturer[24];
    char     model[20];
    char     deviceId[16];
    char     hardwareRev[12];
    char     firmwareRev[24];
    uint8_t  protocolVersion;
    uint8_t  minProtocolVersion;
    uint32_t capabilitiesMask;
    uint8_t  supportedProfilesMask;
};

// Hardware abstraction for NimBLE-Arduino (ESP32) and deterministic mock transport (native tests).
class IBleTransport {
public:
    virtual ~IBleTransport() = default;

    virtual bool init(const char* advertisingName, const BleDeviceInfoPayload& devInfo,
                      IBleTransportCallbacks* callbacks) = 0;
    virtual void shutdown() = 0;

    virtual bool startAdvertising(const char* advertisingName, uint16_t minIntervalUnits,
                                  uint16_t maxIntervalUnits, uint32_t capabilityFlags,
                                  bool pairingAvailable) = 0;
    virtual void stopAdvertising() = 0;

    virtual void disconnectClient(uint16_t connHandle) = 0;
    virtual bool sendFrame(uint16_t connHandle, BleChannel channel, bool indicate,
                           const uint8_t* data, size_t len) = 0;
    virtual bool removeBond(const uint8_t peerAddr[6], uint8_t addrType) = 0;
    virtual void clearAllBonds() = 0;
};

}  // namespace ble
}  // namespace tankview

#endif  // TANKVIEW_I_BLE_TRANSPORT_H
