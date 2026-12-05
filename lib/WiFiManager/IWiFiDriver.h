#ifndef TANKVIEW_IWIFI_DRIVER_H
#define TANKVIEW_IWIFI_DRIVER_H

#include <stddef.h>
#include <stdint.h>

#include "WiFiTypes.h"

namespace tankview {
namespace network {

struct WiFiDriverEvent {
    NetworkEventType     type;
    WiFiDisconnectReason reason;
    uint8_t              rawReasonCode;
    bool                 intentional;
};

// Hardware-independent Wi-Fi driver abstraction (ESP32 WiFi on target, MockWiFiDriver on host).
class IWiFiDriver {
public:
    virtual ~IWiFiDriver() = default;

    virtual bool init() = 0;
    virtual bool setMode(WiFiOperatingMode mode) = 0;
    virtual bool setHostname(const char* hostname) = 0;

    virtual bool startStaConnect(const char* ssid, const char* password,
                                 const StaticIpConfig* staticIp = nullptr) = 0;
    virtual bool disconnectSta() = 0;

    virtual bool startSoftAp(const char* ssid, const char* wpa2Password, const uint8_t ip[4],
                             const uint8_t subnet[4], uint8_t channel, uint8_t maxClients) = 0;
    virtual bool stopSoftAp() = 0;
    virtual bool stopSoftApPreservingSta() { return stopSoftAp(); }

    virtual bool startAsyncScan() = 0;
    virtual bool isScanComplete() const = 0;
    virtual size_t collectScanResults(ScannedNetworkInfo* outBuf, size_t maxResults) = 0;
    virtual void abortActiveScan() {}
    virtual void configureCoexistencePowerSave(bool /*bleActive*/) {}
    virtual bool isAlreadyConnectedTo(const char* /*ssid*/) const { return false; }

    virtual bool popDriverEvent(WiFiDriverEvent& outEvt) = 0;

    virtual bool isStaAssociated() const = 0;
    virtual bool hasStaIp() const = 0;
    virtual int8_t getRssiDbm() const = 0;
    virtual void getLocalIpStr(char* outBuf, size_t maxLen) const = 0;
    virtual void getGatewayIpStr(char* outBuf, size_t maxLen) const = 0;
    virtual uint8_t getSoftApClientCount() const = 0;
    virtual uint8_t getStaChannel() const = 0;
};

}  // namespace network
}  // namespace tankview

#endif  // TANKVIEW_IWIFI_DRIVER_H
