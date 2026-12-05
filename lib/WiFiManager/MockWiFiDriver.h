#ifndef TANKVIEW_MOCK_WIFI_DRIVER_H
#define TANKVIEW_MOCK_WIFI_DRIVER_H

#include <stdio.h>
#include <string.h>

#include "IWiFiDriver.h"

namespace tankview {
namespace network {

enum class MockConnectOutcome : uint8_t {
    SUCCEED = 0,
    AUTH_FAIL,
    AP_NOT_FOUND,
    TIMEOUT,
    DHCP_FAIL
};

// Deterministic host-native mock Wi-Fi driver supporting all Phase 8 Section 30 scenarios.
class MockWiFiDriver : public IWiFiDriver {
public:
    MockWiFiDriver()
        : initialized_(false),
          mode_(WiFiOperatingMode::WIFI_DISABLED),
          associated_(false),
          hasIp_(false),
          apActive_(false),
          apClients_(0U),
          rssiDbm_(-55),
          channel_(6U),
          scanRunning_(false),
          scanDone_(false),
          scanCount_(0U),
          nextOutcome_(MockConnectOutcome::SUCCEED),
          evtHead_(0U),
          evtCount_(0U),
          dropStaOnApStop_(false),
          stopApPreserveCalls_(0UL),
          abortScanCalls_(0UL),
          startStaCalls_(0UL) {
        memset(hostname_, 0, sizeof(hostname_));
        memset(staSsid_, 0, sizeof(staSsid_));
        memset(apSsid_, 0, sizeof(apSsid_));
        memset(apPass_, 0, sizeof(apPass_));
        strncpy(localIp_, "0.0.0.0", sizeof(localIp_) - 1U);
        strncpy(gatewayIp_, "0.0.0.0", sizeof(gatewayIp_) - 1U);
        memset(scanResults_, 0, sizeof(scanResults_));
        memset(evtQueue_, 0, sizeof(evtQueue_));
    }

    bool init() override {
        initialized_ = true;
        return true;
    }

    bool setMode(WiFiOperatingMode mode) override {
        mode_ = mode;
        if (mode == WiFiOperatingMode::WIFI_DISABLED) {
            associated_ = false;
            hasIp_      = false;
            apActive_   = false;
            apClients_  = 0U;
            strncpy(localIp_, "0.0.0.0", sizeof(localIp_) - 1U);
        }
        return true;
    }

    bool setHostname(const char* hostname) override {
        if (hostname == nullptr) {
            return false;
        }
        strncpy(hostname_, hostname, sizeof(hostname_) - 1U);
        hostname_[sizeof(hostname_) - 1U] = '\0';
        return true;
    }

    bool startStaConnect(const char* ssid, const char* password,
                         const StaticIpConfig* /*staticIp*/ = nullptr) override {
        if (!initialized_ || ssid == nullptr || password == nullptr) {
            return false;
        }
        ++startStaCalls_;
        strncpy(staSsid_, ssid, sizeof(staSsid_) - 1U);
        staSsid_[sizeof(staSsid_) - 1U] = '\0';
        associated_                     = false;
        hasIp_                          = false;

        if (nextOutcome_ == MockConnectOutcome::SUCCEED) {
            associated_ = true;
            hasIp_      = true;
            strncpy(localIp_, "192.168.1.42", sizeof(localIp_) - 1U);
            strncpy(gatewayIp_, "192.168.1.1", sizeof(gatewayIp_) - 1U);
            pushEvent({NetworkEventType::EVT_STA_CONNECTED, WiFiDisconnectReason::REASON_NONE, 0U,
                       false});
            pushEvent({NetworkEventType::EVT_STA_GOT_IP, WiFiDisconnectReason::REASON_NONE, 0U,
                       false});
        } else if (nextOutcome_ == MockConnectOutcome::AUTH_FAIL) {
            pushEvent({NetworkEventType::EVT_STA_AUTH_FAILED,
                       WiFiDisconnectReason::REASON_AUTH_FAILED, 202U, false});
        } else if (nextOutcome_ == MockConnectOutcome::AP_NOT_FOUND) {
            pushEvent({NetworkEventType::EVT_STA_DISCONNECTED,
                       WiFiDisconnectReason::REASON_AP_NOT_FOUND, 201U, false});
        } else if (nextOutcome_ == MockConnectOutcome::DHCP_FAIL) {
            associated_ = true;
            hasIp_      = false;
            pushEvent({NetworkEventType::EVT_STA_CONNECTED, WiFiDisconnectReason::REASON_NONE, 0U,
                       false});
        }
        // TIMEOUT leaves associated_=false, hasIp_=false so WiFiManager timeout fires
        return true;
    }

    bool disconnectSta() override {
        associated_ = false;
        hasIp_      = false;
        strncpy(localIp_, "0.0.0.0", sizeof(localIp_) - 1U);
        return true;
    }

    bool startSoftAp(const char* ssid, const char* wpa2Password, const uint8_t /*ip*/[4],
                     const uint8_t /*subnet*/[4], uint8_t channel, uint8_t /*maxClients*/) override {
        if (ssid == nullptr || wpa2Password == nullptr || strlen(wpa2Password) < 8U) {
            return false;  // Strictly reject open / weak AP!
        }
        strncpy(apSsid_, ssid, sizeof(apSsid_) - 1U);
        strncpy(apPass_, wpa2Password, sizeof(apPass_) - 1U);
        channel_  = channel;
        apActive_ = true;
        pushEvent({NetworkEventType::EVT_AP_STARTED, WiFiDisconnectReason::REASON_NONE, 0U, false});
        return true;
    }

    bool stopSoftAp() override {
        apActive_  = false;
        apClients_ = 0U;
        if (mode_ == WiFiOperatingMode::AP_STATION) {
            mode_ = WiFiOperatingMode::STATION;
        } else if (mode_ == WiFiOperatingMode::ACCESS_POINT) {
            mode_ = WiFiOperatingMode::WIFI_DISABLED;
        }
        if (dropStaOnApStop_ && associated_) {
            associated_ = false;
            hasIp_      = false;
            strncpy(localIp_, "0.0.0.0", sizeof(localIp_) - 1U);
            pushEvent({NetworkEventType::EVT_STA_DISCONNECTED,
                       WiFiDisconnectReason::REASON_ASSOC_LOST, 8U, false});
        }
        pushEvent({NetworkEventType::EVT_AP_STOPPED, WiFiDisconnectReason::REASON_NONE, 0U, false});
        return true;
    }

    bool stopSoftApPreservingSta() override {
        ++stopApPreserveCalls_;
        return stopSoftAp();
    }

    void abortActiveScan() override {
        if (scanRunning_) {
            scanRunning_ = false;
            scanDone_    = false;
            ++abortScanCalls_;
        }
    }

    bool isAlreadyConnectedTo(const char* ssid) const override {
        return hasIp_ && ssid != nullptr && strcmp(staSsid_, ssid) == 0;
    }

    bool startAsyncScan() override {
        scanRunning_ = true;
        scanDone_    = true;
        pushEvent(
            {NetworkEventType::EVT_SCAN_COMPLETE, WiFiDisconnectReason::REASON_NONE, 0U, false});
        return true;
    }

    bool isScanComplete() const override { return scanDone_; }

    size_t collectScanResults(ScannedNetworkInfo* outBuf, size_t maxResults) override {
        scanRunning_ = false;
        scanDone_    = false;
        if (outBuf == nullptr || maxResults == 0U) {
            return 0U;
        }
        const size_t n = (scanCount_ < maxResults) ? scanCount_ : maxResults;
        for (size_t i = 0U; i < n; ++i) {
            outBuf[i] = scanResults_[i];
        }
        return n;
    }

    bool popDriverEvent(WiFiDriverEvent& outEvt) override {
        if (evtCount_ == 0U) {
            return false;
        }
        outEvt   = evtQueue_[evtHead_];
        evtHead_ = (evtHead_ + 1U) % kEventQueueCap;
        --evtCount_;
        return true;
    }

    bool isStaAssociated() const override { return associated_; }
    bool hasStaIp() const override { return hasIp_; }
    int8_t getRssiDbm() const override { return associated_ ? rssiDbm_ : -127; }
    void getLocalIpStr(char* outBuf, size_t maxLen) const override {
        snprintf(outBuf, maxLen, "%s", hasIp_ ? localIp_ : "0.0.0.0");
    }
    void getGatewayIpStr(char* outBuf, size_t maxLen) const override {
        snprintf(outBuf, maxLen, "%s", hasIp_ ? gatewayIp_ : "0.0.0.0");
    }
    uint8_t getSoftApClientCount() const override { return apClients_; }
    uint8_t getStaChannel() const override { return channel_; }

    // Test simulation controls
    void setNextConnectOutcome(MockConnectOutcome o) { nextOutcome_ = o; }
    void setDropStaOnApStop(bool drop) { dropStaOnApStop_ = drop; }
    void simulateLinkDrop(WiFiDisconnectReason reason = WiFiDisconnectReason::REASON_BEACON_LOST,
                          uint8_t rawReasonCode = 200U, bool intentional = false) {
        associated_ = false;
        hasIp_      = false;
        strncpy(localIp_, "0.0.0.0", sizeof(localIp_) - 1U);
        pushEvent({NetworkEventType::EVT_STA_DISCONNECTED, reason, rawReasonCode, intentional});
    }
    void simulateAuthFailureEvent(uint8_t rawReasonCode = 202U) {
        associated_ = false;
        hasIp_      = false;
        strncpy(localIp_, "0.0.0.0", sizeof(localIp_) - 1U);
        pushEvent({NetworkEventType::EVT_STA_AUTH_FAILED, WiFiDisconnectReason::REASON_AUTH_FAILED,
                   rawReasonCode, false});
    }
    void simulateLostIp() {
        hasIp_ = false;
        strncpy(localIp_, "0.0.0.0", sizeof(localIp_) - 1U);
        pushEvent({NetworkEventType::EVT_STA_LOST_IP, WiFiDisconnectReason::REASON_DHCP_FAILED, 0U,
                   false});
    }
    void simulateSilentLinkLoss() {
        associated_ = false;
        hasIp_      = false;
        strncpy(localIp_, "0.0.0.0", sizeof(localIp_) - 1U);
    }
    void pushRawDriverEvent(const WiFiDriverEvent& e) { pushEvent(e); }
    uint32_t getStopApPreserveCalls() const { return stopApPreserveCalls_; }
    uint32_t getAbortScanCalls() const { return abortScanCalls_; }
    uint32_t getStartStaCalls() const { return startStaCalls_; }
    void setScannedNetworks(const ScannedNetworkInfo* list, size_t count) {
        scanCount_ = (count > app_config::WIFI_MAX_SCAN_RESULTS)
                         ? app_config::WIFI_MAX_SCAN_RESULTS
                         : count;
        for (size_t i = 0U; i < scanCount_; ++i) {
            scanResults_[i] = list[i];
        }
    }
    void setApClientCount(uint8_t n) { apClients_ = n; }
    void setRssiDbm(int8_t r) { rssiDbm_ = r; }
    bool isSoftApActive() const { return apActive_; }
    const char* getActiveApPassword() const { return apPass_; }
    const char* getHostname() const { return hostname_; }
    WiFiOperatingMode getMode() const { return mode_; }

private:
    static constexpr size_t kEventQueueCap = 16U;
    void pushEvent(const WiFiDriverEvent& e) {
        if (evtCount_ >= kEventQueueCap) {
            return;
        }
        const size_t tail = (evtHead_ + evtCount_) % kEventQueueCap;
        evtQueue_[tail]   = e;
        ++evtCount_;
    }

    bool               initialized_;
    WiFiOperatingMode  mode_;
    bool               associated_;
    bool               hasIp_;
    bool               apActive_;
    uint8_t            apClients_;
    int8_t             rssiDbm_;
    uint8_t            channel_;
    bool               scanRunning_;
    bool               scanDone_;
    ScannedNetworkInfo scanResults_[app_config::WIFI_MAX_SCAN_RESULTS];
    size_t             scanCount_;
    MockConnectOutcome nextOutcome_;
    char               hostname_[32];
    char               staSsid_[33];
    char               apSsid_[33];
    char               apPass_[65];
    char               localIp_[16];
    char               gatewayIp_[16];
    WiFiDriverEvent    evtQueue_[kEventQueueCap];
    size_t             evtHead_;
    size_t             evtCount_;
    bool               dropStaOnApStop_;
    uint32_t           stopApPreserveCalls_;
    uint32_t           abortScanCalls_;
    uint32_t           startStaCalls_;
};

}  // namespace network
}  // namespace tankview

#endif  // TANKVIEW_MOCK_WIFI_DRIVER_H
