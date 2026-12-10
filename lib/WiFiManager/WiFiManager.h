#ifndef TANKVIEW_WIFI_MANAGER_H
#define TANKVIEW_WIFI_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#ifdef ARDUINO
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#endif

#include "DeviceIdentity.h"
#include "HalInterfaces.h"
#include "IWiFiDriver.h"
#include "NetworkConfigStore.h"
#include "WiFiTypes.h"

namespace tankview {
namespace network {

// Centralized Wi-Fi Manager (Phase 8 Sections 4, 5, 6, 11, 13, 14, 15, 21, 24).
// - Exclusively owns Wi-Fi radio state, operating modes, scanning, and reconnection backoff.
// - Completely decoupled from PumpController, SafetyManager, SensorManager, and PredictionEngine.
// - Non-blocking: never blocks startup or control loops waiting for Wi-Fi.
class WiFiManager {
public:
    WiFiManager(IWiFiDriver& driver, const hal::IClock& clock,
                identity::DeviceIdentityService& identity, NetworkConfigStore& configStore);
    ~WiFiManager();

    // Non-blocking boot init: loads saved dual-slot network config & determines initial state
    // (never blocks waiting for Wi-Fi; preserves 100% offline functionality).
    NetworkConfigLoadReport init();

    // Non-blocking periodic tick executed on Core 0 NetworkTask.
    void tick();

    // Structured command interface (all 12 Section 21 commands)
    NetworkCommandResult executeCommand(const NetworkCommand& cmd);

    // Provisioning & standalone Direct AP coordination helpers
    bool enterProvisioningAp(const char* wpa2Password);
    bool exitProvisioningAp(bool preserveConnectedSta);
    bool enableLocalAccessPointMode();
    bool toggleStandaloneAp();
    // STRICTLY for physical ST7567 GLCD rendering — NEVER emit over REST/WS/BLE/Serial!
    bool getDeviceApPasswordForGlcd(char* outBuf, size_t maxLen);
    bool beginCandidateStaTest(const char* ssid, const char* password);
    bool commitCandidateCredentials(const char* ssid, const char* password);
    void abortCandidateStaTest();

    // Asynchronous rate-limited scan API
    NetworkCommandResult requestAsyncScan();
    ScanStatus getScanStatus() const { return scanStatus_; }
    size_t getCachedScanResults(ScannedNetworkInfo* outBuf, size_t maxResults) const;

    // Network-only reset (preserves sensors, calibrations, pump, history, models & safety lockouts)
    storage::StorageResult resetNetworkConfiguration();

    // External status hooks (updated by MdnsService / NtpSyncManager / ProvisioningManager)
    void setMdnsActive(bool active) { mdnsActive_ = active; }
    void setProvisioningRemainingSec(uint32_t remSec) { provRemainingSec_ = remSec; }
    void setInternetStatus(bool verified, bool known);
    void setTimeSyncTelemetry(timesvc::TimeValidity validity, uint64_t lastEpochSec,
                              uint32_t syncAgeSec);
    void configureCoexistencePowerSave(bool bleActive);

    NetworkState getState() const { return state_; }
    StaLinkState getStaState() const { return staState_; }
    ApLinkState getApState() const { return apState_; }
    NetworkAvailability getAvailability() const { return availability_; }
    const NetworkConfiguration& getConfig() const { return cfg_; }
    bool isCandidateTestInProgress() const { return candidateTestActive_; }
    bool didCandidateTestSucceed() const { return candidateTestSucceeded_; }
    bool didCandidateTestFail() const { return candidateTestFailed_; }
    WiFiDisconnectReason getLastDisconnectReason() const { return lastDisconnectReason_; }
    bool popEvent(NetworkEvent& outEvt);

    // Read-only telemetry snapshot (STRICTLY ZERO passwords or provisioning secrets!)
    NetworkTelemetrySnapshot getTelemetrySnapshot() const;

private:
    void processDriverEvents(hal::TimeMs nowMs);
    void scheduleReconnect(hal::TimeMs nowMs, WiFiDisconnectReason reason);
    bool startProtectedLocalAp(WiFiOperatingMode radioMode);
    void stopFallbackApIfIdle();
    void refreshAvailability();
    void pushEvent(NetworkEventType type, hal::TimeMs nowMs,
                   WiFiDisconnectReason reason = WiFiDisconnectReason::REASON_NONE);
    uint32_t computeBackoffSec(uint8_t failureCount) const;

    IWiFiDriver&                     driver_;
    const hal::IClock&               clock_;
    identity::DeviceIdentityService& identity_;
    NetworkConfigStore&              configStore_;

    NetworkConfiguration             cfg_;
    bool                             initialized_;
    NetworkState                     state_;
    StaLinkState                     staState_;
    ApLinkState                      apState_;
    NetworkAvailability              availability_;

    bool                             internetKnown_;
    bool                             internetVerified_;
    bool                             mdnsActive_;
    uint32_t                         provRemainingSec_;

    hal::TimeMs                      connectStartMs_;
    hal::TimeMs                      connectedSinceMs_;
    hal::TimeMs                      nextReconnectMs_;
    uint32_t                         reconnectCount_;
    uint8_t                          consecutiveFailures_;
    bool                             authFailureHalted_;
    bool                             everConnectedWithCurrentCreds_;
    bool                             fallbackApActive_;
    WiFiDisconnectReason             lastDisconnectReason_;
    uint8_t                          lastRawDisconnectCode_;
    bool                             lastDisconnectIntentional_;
    uint32_t                         lastConnectionDurationSec_;
    uint32_t                         unexpectedDisconnectCount_;
    uint32_t                         intentionalDisconnectCount_;
    hal::TimeMs                      linkMismatchStartMs_;

    // Candidate verification state during provisioning (verify-before-commit!)
    bool                             candidateTestActive_;
    bool                             candidateTestSucceeded_;
    bool                             candidateTestFailed_;
    char                             candidateSsid_[33];

    // Rate-limited asynchronous scan cache
    ScanStatus                       scanStatus_;
    hal::TimeMs                      lastScanMs_;
    ScannedNetworkInfo               cachedScans_[app_config::WIFI_MAX_SCAN_RESULTS];
    size_t                           cachedScanCount_;

    // Time sync telemetry mirror
    timesvc::TimeValidity            timeValidity_;
    uint64_t                         lastTimeSyncEpochSec_;
    uint32_t                         timeSyncAgeSec_;

    // Bounded network event ring
    NetworkEvent                     events_[app_config::IPC_NET_EVT_QUEUE_DEPTH];
    size_t                           evtHead_;
    size_t                           evtCount_;
    mutable uint32_t                 snapSeq_;
#ifdef ARDUINO
    mutable SemaphoreHandle_t        lock_;
#endif
};

}  // namespace network
}  // namespace tankview

#endif  // TANKVIEW_WIFI_MANAGER_H
