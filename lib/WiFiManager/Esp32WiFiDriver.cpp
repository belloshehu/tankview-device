#ifdef ARDUINO

#include "Esp32WiFiDriver.h"

#include <WiFi.h>
#include <stdio.h>
#include <string.h>

namespace tankview {
namespace network {

QueueHandle_t Esp32WiFiDriver::sEventQueue_ = nullptr;

namespace {

WiFiSecurityType mapAuthMode(wifi_auth_mode_t auth) {
    switch (auth) {
        case WIFI_AUTH_OPEN:
            return WiFiSecurityType::SEC_OPEN;
        case WIFI_AUTH_WEP:
            return WiFiSecurityType::SEC_WEP;
        case WIFI_AUTH_WPA_PSK:
            return WiFiSecurityType::SEC_WPA_PSK;
        case WIFI_AUTH_WPA2_PSK:
            return WiFiSecurityType::SEC_WPA2_PSK;
        case WIFI_AUTH_WPA_WPA2_PSK:
            return WiFiSecurityType::SEC_WPA_WPA2_PSK;
        case WIFI_AUTH_WPA3_PSK:
            return WiFiSecurityType::SEC_WPA3_PSK;
        default:
            return WiFiSecurityType::SEC_UNKNOWN;
    }
}

WiFiDisconnectReason mapDisconnectReason(uint8_t r) {
    switch (r) {
        case WIFI_REASON_AUTH_FAIL:
        case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_HANDSHAKE_TIMEOUT:
            return WiFiDisconnectReason::REASON_AUTH_FAILED;
        case WIFI_REASON_NO_AP_FOUND:
            return WiFiDisconnectReason::REASON_AP_NOT_FOUND;
        case WIFI_REASON_BEACON_TIMEOUT:
            return WiFiDisconnectReason::REASON_BEACON_LOST;
        default:
            return WiFiDisconnectReason::REASON_ASSOC_LOST;
    }
}

}  // namespace

Esp32WiFiDriver::Esp32WiFiDriver() : initialized_(false), scanActive_(false) {}

Esp32WiFiDriver::~Esp32WiFiDriver() {
    if (sEventQueue_ != nullptr) {
        vQueueDelete(sEventQueue_);
        sEventQueue_ = nullptr;
    }
}

void Esp32WiFiDriver::enqueueFromCallback(const WiFiDriverEvent& evt) {
    if (sEventQueue_ != nullptr) {
        xQueueSend(sEventQueue_, &evt, 0);  // Strictly non-blocking inside Wi-Fi event task!
    }
}

bool Esp32WiFiDriver::init() {
    if (initialized_) {
        return true;
    }
    if (sEventQueue_ == nullptr) {
        sEventQueue_ = xQueueCreate(16U, sizeof(WiFiDriverEvent));
        if (sEventQueue_ == nullptr) {
            return false;
        }
    }

    WiFi.persistent(false);  // TankView NetworkConfigStore owns dual-slot NVS persistence!
    WiFi.setAutoReconnect(false);  // WiFiManager manages exponential backoff deterministically

    WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info) {
        switch (event) {
            case ARDUINO_EVENT_WIFI_STA_CONNECTED:
                enqueueFromCallback(
                    {NetworkEventType::EVT_STA_CONNECTED, WiFiDisconnectReason::REASON_NONE});
                break;
            case ARDUINO_EVENT_WIFI_STA_GOT_IP:
                enqueueFromCallback(
                    {NetworkEventType::EVT_STA_GOT_IP, WiFiDisconnectReason::REASON_NONE});
                break;
            case ARDUINO_EVENT_WIFI_STA_DISCONNECTED: {
                const WiFiDisconnectReason dr =
                    mapDisconnectReason(info.wifi_sta_disconnected.reason);
                enqueueFromCallback({dr == WiFiDisconnectReason::REASON_AUTH_FAILED
                                         ? NetworkEventType::EVT_STA_AUTH_FAILED
                                         : NetworkEventType::EVT_STA_DISCONNECTED,
                                     dr});
                break;
            }
            case ARDUINO_EVENT_WIFI_AP_START:
                enqueueFromCallback(
                    {NetworkEventType::EVT_AP_STARTED, WiFiDisconnectReason::REASON_NONE});
                break;
            case ARDUINO_EVENT_WIFI_AP_STOP:
                enqueueFromCallback(
                    {NetworkEventType::EVT_AP_STOPPED, WiFiDisconnectReason::REASON_NONE});
                break;
            case ARDUINO_EVENT_WIFI_AP_STACONNECTED:
                enqueueFromCallback(
                    {NetworkEventType::EVT_AP_CLIENT_CONNECTED, WiFiDisconnectReason::REASON_NONE});
                break;
            case ARDUINO_EVENT_WIFI_AP_STADISCONNECTED:
                enqueueFromCallback({NetworkEventType::EVT_AP_CLIENT_DISCONNECTED,
                                     WiFiDisconnectReason::REASON_NONE});
                break;
            case ARDUINO_EVENT_WIFI_SCAN_DONE:
                enqueueFromCallback(
                    {NetworkEventType::EVT_SCAN_COMPLETE, WiFiDisconnectReason::REASON_NONE});
                break;
            default:
                break;
        }
    });

    initialized_ = true;
    return true;
}

bool Esp32WiFiDriver::setMode(WiFiOperatingMode mode) {
    switch (mode) {
        case WiFiOperatingMode::WIFI_DISABLED:
            return WiFi.mode(WIFI_OFF);
        case WiFiOperatingMode::STATION:
            return WiFi.mode(WIFI_STA);
        case WiFiOperatingMode::ACCESS_POINT:
            return WiFi.mode(WIFI_AP);
        case WiFiOperatingMode::AP_STATION:
            return WiFi.mode(WIFI_AP_STA);
        default:
            return false;
    }
}

bool Esp32WiFiDriver::setHostname(const char* hostname) {
    if (hostname == nullptr || hostname[0] == '\0') {
        return false;
    }
    return WiFi.setHostname(hostname);
}

bool Esp32WiFiDriver::startStaConnect(const char* ssid, const char* password,
                                      const StaticIpConfig* staticIp) {
    if (ssid == nullptr || password == nullptr) {
        return false;
    }
    if (staticIp != nullptr && staticIp->enabled) {
        IPAddress ip(staticIp->ip[0], staticIp->ip[1], staticIp->ip[2], staticIp->ip[3]);
        IPAddress gw(staticIp->gateway[0], staticIp->gateway[1], staticIp->gateway[2],
                     staticIp->gateway[3]);
        IPAddress sn(staticIp->subnet[0], staticIp->subnet[1], staticIp->subnet[2],
                     staticIp->subnet[3]);
        IPAddress dns(staticIp->dnsPrimary[0], staticIp->dnsPrimary[1], staticIp->dnsPrimary[2],
                      staticIp->dnsPrimary[3]);
        WiFi.config(ip, gw, sn, dns);
    }
    WiFi.begin(ssid, password);
    return true;
}

bool Esp32WiFiDriver::disconnectSta() {
    return WiFi.disconnect(false, false);
}

bool Esp32WiFiDriver::startSoftAp(const char* ssid, const char* wpa2Password, const uint8_t ip[4],
                                  const uint8_t subnet[4], uint8_t channel, uint8_t maxClients) {
    if (ssid == nullptr || wpa2Password == nullptr || strlen(wpa2Password) < 8U) {
        return false;  // WPA2 password mandatory
    }
    IPAddress apIp(ip[0], ip[1], ip[2], ip[3]);
    IPAddress apSn(subnet[0], subnet[1], subnet[2], subnet[3]);
    WiFi.softAPConfig(apIp, apIp, apSn);
    return WiFi.softAP(ssid, wpa2Password, channel, 0 /* not hidden */, maxClients);
}

bool Esp32WiFiDriver::stopSoftAp() {
    return WiFi.softAPdisconnect(true);
}

bool Esp32WiFiDriver::startAsyncScan() {
    const int16_t rc = WiFi.scanNetworks(true /* async */, false /* show_hidden */);
    scanActive_      = (rc == WIFI_SCAN_RUNNING || rc >= 0);
    return scanActive_;
}

bool Esp32WiFiDriver::isScanComplete() const {
    return WiFi.scanComplete() >= 0;
}

size_t Esp32WiFiDriver::collectScanResults(ScannedNetworkInfo* outBuf, size_t maxResults) {
    const int16_t count = WiFi.scanComplete();
    scanActive_         = false;
    if (count <= 0 || outBuf == nullptr || maxResults == 0U) {
        WiFi.scanDelete();
        return 0U;
    }
    const size_t n = (static_cast<size_t>(count) < maxResults) ? static_cast<size_t>(count)
                                                               : maxResults;
    for (size_t i = 0U; i < n; ++i) {
        ScannedNetworkInfo& dst = outBuf[i];
        memset(&dst, 0, sizeof(dst));
        String ss = WiFi.SSID(static_cast<uint8_t>(i));
        strncpy(dst.ssid, ss.c_str(), sizeof(dst.ssid) - 1U);
        dst.rssiDbm  = static_cast<int8_t>(WiFi.RSSI(static_cast<uint8_t>(i)));
        dst.security = mapAuthMode(WiFi.encryptionType(static_cast<uint8_t>(i)));
        dst.channel  = static_cast<uint8_t>(WiFi.channel(static_cast<uint8_t>(i)));
        dst.hidden   = (dst.ssid[0] == '\0');
    }
    WiFi.scanDelete();
    return n;
}

bool Esp32WiFiDriver::popDriverEvent(WiFiDriverEvent& outEvt) {
    if (sEventQueue_ == nullptr) {
        return false;
    }
    return (xQueueReceive(sEventQueue_, &outEvt, 0) == pdTRUE);
}

bool Esp32WiFiDriver::isStaAssociated() const { return WiFi.status() == WL_CONNECTED; }

bool Esp32WiFiDriver::hasStaIp() const {
    return WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0, 0, 0, 0);
}

int8_t Esp32WiFiDriver::getRssiDbm() const {
    return isStaAssociated() ? static_cast<int8_t>(WiFi.RSSI()) : -127;
}

void Esp32WiFiDriver::getLocalIpStr(char* outBuf, size_t maxLen) const {
    if (hasStaIp()) {
        const IPAddress ip = WiFi.localIP();
        snprintf(outBuf, maxLen, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
    } else {
        snprintf(outBuf, maxLen, "0.0.0.0");
    }
}

void Esp32WiFiDriver::getGatewayIpStr(char* outBuf, size_t maxLen) const {
    if (hasStaIp()) {
        const IPAddress gw = WiFi.gatewayIP();
        snprintf(outBuf, maxLen, "%u.%u.%u.%u", gw[0], gw[1], gw[2], gw[3]);
    } else {
        snprintf(outBuf, maxLen, "0.0.0.0");
    }
}

uint8_t Esp32WiFiDriver::getSoftApClientCount() const {
    return static_cast<uint8_t>(WiFi.softAPgetStationNum());
}

uint8_t Esp32WiFiDriver::getStaChannel() const {
    return static_cast<uint8_t>(WiFi.channel());
}

}  // namespace network
}  // namespace tankview

#endif  // ARDUINO
