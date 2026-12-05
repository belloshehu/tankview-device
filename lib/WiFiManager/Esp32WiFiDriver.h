#ifndef TANKVIEW_ESP32_WIFI_DRIVER_H
#define TANKVIEW_ESP32_WIFI_DRIVER_H

#ifdef ARDUINO

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "IWiFiDriver.h"

namespace tankview {
namespace network {

// ESP32 Arduino/ESP-IDF Wi-Fi driver.
// Wi-Fi event callbacks perform minimal work: enqueue a small WiFiDriverEvent into a bounded
// FreeRTOS queue and never touch PumpController, SafetyManager, flash, or display!
class Esp32WiFiDriver : public IWiFiDriver {
public:
    Esp32WiFiDriver();
    ~Esp32WiFiDriver() override;

    bool init() override;
    bool setMode(WiFiOperatingMode mode) override;
    bool setHostname(const char* hostname) override;

    bool startStaConnect(const char* ssid, const char* password,
                         const StaticIpConfig* staticIp = nullptr) override;
    bool disconnectSta() override;

    bool startSoftAp(const char* ssid, const char* wpa2Password, const uint8_t ip[4],
                     const uint8_t subnet[4], uint8_t channel, uint8_t maxClients) override;
    bool stopSoftAp() override;
    bool stopSoftApPreservingSta() override;

    bool startAsyncScan() override;
    bool isScanComplete() const override;
    size_t collectScanResults(ScannedNetworkInfo* outBuf, size_t maxResults) override;
    void abortActiveScan() override;
    void configureCoexistencePowerSave(bool bleActive) override;
    bool isAlreadyConnectedTo(const char* ssid) const override;

    bool popDriverEvent(WiFiDriverEvent& outEvt) override;

    bool isStaAssociated() const override;
    bool hasStaIp() const override;
    int8_t getRssiDbm() const override;
    void getLocalIpStr(char* outBuf, size_t maxLen) const override;
    void getGatewayIpStr(char* outBuf, size_t maxLen) const override;
    uint8_t getSoftApClientCount() const override;
    uint8_t getStaChannel() const override;

private:
    static void enqueueFromCallback(const WiFiDriverEvent& evt);
    static QueueHandle_t    sEventQueue_;
    static volatile uint8_t sIntentionalDisconnectPending_;
    bool                    initialized_;
    bool                    scanActive_;
    bool                    staticIpApplied_;
    bool                    bleCoexActive_;
};

}  // namespace network
}  // namespace tankview

#endif  // ARDUINO
#endif  // TANKVIEW_ESP32_WIFI_DRIVER_H
