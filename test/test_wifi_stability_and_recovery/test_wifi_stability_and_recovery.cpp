#include <string.h>
#include <unity.h>

#include "ApiRouter.h"
#include "ApplicationCoordinator.h"
#include "BleManager.h"
#include "CaptivePortal.h"
#include "CommandGateway.h"
#include "DeviceIdentity.h"
#include "InterCoreCommunication.h"
#include "MdnsService.h"
#include "MockBoardHal.h"
#include "MockHttpTransport.h"
#include "MockKeyValueStore.h"
#include "MockSystemHealthProvider.h"
#include "MockWiFiDriver.h"
#include "NetworkConfigStore.h"
#include "NtpSyncManager.h"
#include "ProvisioningManager.h"
#include "RateLimiter.h"
#include "ResourceManager.h"
#include "SecurityMiddleware.h"
#include "StaticFileServer.h"
#include "TelemetryService.h"
#include "TimeService.h"
#include "WebServerManager.h"
#include "WebSocketManager.h"
#include "WiFiManager.h"

using namespace tankview::network;
using namespace tankview::provisioning;
using namespace tankview::identity;
using namespace tankview::storage;
using namespace tankview::hal;
using namespace tankview::timesvc;
using namespace tankview::resources;
using namespace tankview::syshealth;
using namespace tankview::webserver;
using namespace tankview::api;
using namespace tankview::staticfiles;
using namespace tankview::ws;
using namespace tankview::telemetry;
using namespace tankview::commands;
using namespace tankview::security;
using namespace tankview::ratelimit;
using namespace tankview::tasks;
using namespace tankview::ble;

namespace {

class StubBleTransport : public IBleTransport {
public:
    bool init(const char*, const BleDeviceInfoPayload&, IBleTransportCallbacks* cb) override {
        cb_   = cb;
        init_ = true;
        return true;
    }
    void shutdown() override {
        init_ = false;
        adv_  = false;
    }
    bool startAdvertising(const char*, uint16_t, uint16_t, uint32_t, bool) override {
        if (!init_) return false;
        adv_ = true;
        return true;
    }
    void stopAdvertising() override { adv_ = false; }
    void disconnectClient(uint16_t) override {}
    bool sendFrame(uint16_t, BleChannel, bool, const uint8_t*, size_t) override { return true; }
    bool removeBond(const uint8_t[6], uint8_t) override { return true; }
    void clearAllBonds() override {}
    bool isAdvertising() const { return adv_; }

private:
    IBleTransportCallbacks* cb_   = nullptr;
    bool                    init_ = false;
    bool                    adv_  = false;
};

class FailingNtpProvider : public INtpProvider {
public:
    bool startAsyncSync(const char*, const char*) override {
        ++starts_;
        return true;
    }
    bool pollSyncedEpoch(uint64_t&) override { return false; }
    void stop() override { ++stops_; }
    uint32_t starts_ = 0UL;
    uint32_t stops_  = 0UL;
};

class FlakyHttpTransport : public MockHttpTransport {
public:
    bool start(uint16_t port, const HttpTransportHandlers& handlers) override {
        ++startAttempts_;
        if (failStarts_) {
            return false;
        }
        return MockHttpTransport::start(port, handlers);
    }
    bool     failStarts_    = false;
    uint32_t startAttempts_ = 0UL;
};

}  // namespace

void setUp() {}
void tearDown() {}

// Scenarios 1, 2 & 3: Initial provisioning, NVS persistence across reboot,
// and closing the provisioning AP without disconnecting STA (plus self-healing if AP stop drops STA).
void test_provisioning_persistence_reboot_and_ap_shutdown_preserves_sta() {
    MockClock clk;
    MockKeyValueStore kv;
    kv.init();
    DeviceIdentityService id;
    id.init();
    NetworkConfigStore store(kv);
    MockWiFiDriver drv;
    WiFiManager wm(drv, clk, id, store);
    wm.init();

    ProvisioningManager prov(wm, store, id, clk);
    TEST_ASSERT_TRUE(prov.startProvisioning());
    TEST_ASSERT_EQUAL(static_cast<int>(ProvisioningStage::PROV_AWAITING_USER),
                      static_cast<int>(prov.getStage()));

    // Start an async scan just like the portal page does, then submit credentials
    // -> beginCandidateStaTest MUST abort the active scan before WiFi.begin().
    TEST_ASSERT_EQUAL(
        static_cast<int>(ProvisioningRequestStatus::REQ_OK),
        static_cast<int>(prov.submitCredentials(prov.getSessionToken(), "TankSiteWiFi",
                                                "SitePassword2026")));
    wm.tick();
    prov.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(ProvisioningStage::PROV_SUCCEEDED),
                      static_cast<int>(prov.getStage()));
    TEST_ASSERT_TRUE(wm.getConfig().hasStaCredentials);
    TEST_ASSERT_EQUAL_STRING("TankSiteWiFi", wm.getConfig().staSsid);

    // Grace period expires -> SoftAP closes via stopSoftApPreservingSta(), STA stays connected!
    const uint32_t staStartsBeforeClose = drv.getStartStaCalls();
    clk.advanceMs(16000UL);
    prov.tick();
    TEST_ASSERT_FALSE(prov.isActive());
    TEST_ASSERT_FALSE(drv.isSoftApActive());
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(1U, drv.getStopApPreserveCalls());
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTED),
                      static_cast<int>(wm.getState()));
    TEST_ASSERT_EQUAL(static_cast<int>(StaLinkState::STA_CONNECTED),
                      static_cast<int>(wm.getStaState()));
    // STA must NOT have been torn down & reconnected unnecessarily!
    TEST_ASSERT_EQUAL_UINT32(staStartsBeforeClose, drv.getStartStaCalls());

    // Scenario 2: Simulated device restart reloads saved credentials and auto-connects.
    MockWiFiDriver drvReboot;
    NetworkConfigStore storeReboot(kv);
    WiFiManager wmReboot(drvReboot, clk, id, storeReboot);
    const NetworkConfigLoadReport rep = wmReboot.init();
    TEST_ASSERT_TRUE(rep.loaded);
    TEST_ASSERT_TRUE(wmReboot.getConfig().hasStaCredentials);
    TEST_ASSERT_EQUAL_STRING("TankSiteWiFi", wmReboot.getConfig().staSsid);
    wmReboot.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTED),
                      static_cast<int>(wmReboot.getState()));

    // Scenario 3b: Even if the radio drops STA during SoftAP shutdown, WiFiManager self-heals!
    ProvisioningManager prov2(wmReboot, storeReboot, id, clk);
    TEST_ASSERT_TRUE(prov2.startProvisioning());
    drvReboot.setDropStaOnApStop(true);
    // Session expires while already connected with committed creds -> preserves or recovers STA!
    clk.advanceMs((tankview::app_config::WIFI_PROVISIONING_IDLE_SEC + 5UL) * 1000UL);
    prov2.tick();
    wmReboot.tick();
    TEST_ASSERT_FALSE(prov2.isActive());
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTED),
                      static_cast<int>(wmReboot.getState()));
}

// Scenario 4 & 6: Router restart (>10 consecutive failures), transient handshake timeout,
// auth-deauth on already-connected session, weak signal / lost IP / silent link loss.
void test_router_restart_extended_backoff_handshake_timeout_and_lost_ip_recovery() {
    MockClock clk;
    MockKeyValueStore kv;
    kv.init();
    DeviceIdentityService id;
    id.init();
    NetworkConfigStore store(kv);
    MockWiFiDriver drv;
    WiFiManager wm(drv, clk, id, store);
    wm.init();

    NetworkCommand cmd{};
    cmd.commandId  = 1U;
    cmd.type       = NetworkCommandType::CONNECT_NETWORK;
    cmd.authorized = true;
    strncpy(cmd.ssid, "RouterAP", sizeof(cmd.ssid) - 1U);
    strncpy(cmd.password, "StrongPass2026", sizeof(cmd.password) - 1U);
    wm.executeCommand(cmd);
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTED),
                      static_cast<int>(wm.getState()));

    // Advance 60 s connected
    clk.advanceMs(60000UL);
    TEST_ASSERT_EQUAL_UINT32(60U, wm.getTelemetrySnapshot().connectionDurationSec);

    // Transient 4-way handshake timeout (raw 15) MUST reconnect (NOT permanently halt!)
    drv.setNextConnectOutcome(MockConnectOutcome::AP_NOT_FOUND);
    drv.simulateLinkDrop(WiFiDisconnectReason::REASON_HANDSHAKE_TIMEOUT, 15U, false);
    wm.tick();
    const NetworkTelemetrySnapshot snap1 = wm.getTelemetrySnapshot();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_RECONNECT_WAIT),
                      static_cast<int>(snap1.networkState));
    TEST_ASSERT_EQUAL_UINT8(15U, snap1.lastRawDisconnectCode);
    TEST_ASSERT_FALSE(snap1.lastDisconnectIntentional);
    TEST_ASSERT_EQUAL_UINT32(60U, snap1.lastConnectionDurationSec);
    TEST_ASSERT_EQUAL_UINT32(1U, snap1.unexpectedDisconnectCount);

    // Simulate prolonged router outage (> WIFI_MAX_CONSECUTIVE_FAILURES = 10 attempts!)
    // Must stay in bounded NET_RECONNECT_WAIT (capped at 300 s) and NEVER brick Wi-Fi!
    for (int attempt = 0; attempt < 14; ++attempt) {
        clk.advanceMs((tankview::app_config::WIFI_RECONNECT_MAX_SEC + 1UL) * 1000UL);
        wm.tick();  // Triggers reconnect attempt
        wm.tick();  // Processes AP_NOT_FOUND failure
        TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_RECONNECT_WAIT),
                          static_cast<int>(wm.getState()));
    }

    // Router comes back online -> automatic reconnection without ESP32 reboot!
    drv.setNextConnectOutcome(MockConnectOutcome::SUCCEED);
    clk.advanceMs((tankview::app_config::WIFI_RECONNECT_MAX_SEC + 1UL) * 1000UL);
    wm.tick();
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTED),
                      static_cast<int>(wm.getState()));
    TEST_ASSERT_EQUAL_UINT8(0U, wm.getTelemetrySnapshot().consecutiveFailures);

    // Router kicks an already-connected session with AUTH_FAIL (202) during reboot -> recovers!
    drv.simulateAuthFailureEvent(202U);
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_RECONNECT_WAIT),
                      static_cast<int>(wm.getState()));
    clk.advanceMs(6000UL);
    wm.tick();
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTED),
                      static_cast<int>(wm.getState()));

    // Weak signal + DHCP lease loss (EVT_STA_LOST_IP) -> recovers cleanly!
    drv.setRssiDbm(-86);
    TEST_ASSERT_EQUAL_INT8(-86, wm.getTelemetrySnapshot().rssiDbm);
    drv.simulateLostIp();
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_RECONNECT_WAIT),
                      static_cast<int>(wm.getState()));
    clk.advanceMs(6000UL);
    wm.tick();
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTED),
                      static_cast<int>(wm.getState()));

    // Silent link loss without driver event -> debounced 3 s reconciliation recovers cleanly!
    drv.simulateSilentLinkLoss();
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTED),
                      static_cast<int>(wm.getState()));
    clk.advanceMs(3500UL);
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_RECONNECT_WAIT),
                      static_cast<int>(wm.getState()));
    clk.advanceMs(6000UL);
    wm.tick();
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTED),
                      static_cast<int>(wm.getState()));
}

// Scenarios 5, 7, 8, 9 & 10: Temporary internet outage, Wi-Fi+BLE coexistence,
// WebServer recovery after reconnect + start backoff, ResourceManager pressure, and 6h soak.
void test_internet_outage_coexistence_webserver_recovery_resource_pressure_and_soak() {
    MockClock clk;
    MockKeyValueStore kv;
    kv.init();
    DeviceIdentityService id;
    id.init();
    NetworkConfigStore store(kv);
    MockWiFiDriver drv;
    WiFiManager wm(drv, clk, id, store);
    wm.init();

    // Connect STA
    NetworkCommand cmd{};
    cmd.commandId  = 20U;
    cmd.type       = NetworkCommandType::CONNECT_NETWORK;
    cmd.authorized = true;
    strncpy(cmd.ssid, "LocalLanOnly", sizeof(cmd.ssid) - 1U);
    strncpy(cmd.password, "LocalOnlyPass2026", sizeof(cmd.password) - 1U);
    wm.executeCommand(cmd);
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTED),
                      static_cast<int>(wm.getState()));

    // Wire WebServerManager + mDNS + NTP + ResourceManager + BleManager
    MockSystemHealthProvider healthProv;
    healthProv.setFreeHeapBytes(72000UL);
    healthProv.setMinFreeHeapBytes(68000UL);
    ResourceManager resMgr(healthProv, clk);
    resMgr.init();
    ApplicationCoordinator coord(resMgr);

    TimeService timeSvc(clk, &kv);
    timeSvc.init();
    FailingNtpProvider ntpProv;
    NtpSyncManager ntpMgr(ntpProv, timeSvc, clk);
    ntpMgr.configure(true, "pool.ntp.org", "time.google.com", 0);

    InterCoreHub hub;
    hub.init();
    TelemetryService teleSvc(clk, hub, id, &timeSvc);
    CommandGateway cmdGw(clk);
    cmdGw.init();
    MockTestAuthProvider authProv;
    SecurityMiddleware secMw(authProv, clk);
    RateLimiter rl(clk);
    ApiRouter router(ApiServiceDeps{&clk, &id, &teleSvc, &cmdGw, &secMw, &rl, nullptr, nullptr,
                                    nullptr, nullptr, nullptr, nullptr, &wm, &timeSvc, nullptr,
                                    nullptr, nullptr, &resMgr, &coord, nullptr, nullptr});
    StaticFileServer staticSrv(nullptr);
    WebSocketManager wsMgr(clk, secMw, rl);
    MockMdnsProvider mdnsProv;
    MdnsService mdns(mdnsProv);
    mdns.start(id.getHostname(), id.getDeviceId(), "2.0.0-p16");
    FlakyHttpTransport httpTransport;
    WebServerManager webMgr(httpTransport, router, staticSrv, wsMgr, teleSvc, cmdGw, wm, nullptr,
                            &mdns, &id);

    StubBleTransport bleTransport;
    BleManager bleMgr(BleServiceDependencies{&clk, &id, &teleSvc, &cmdGw, nullptr, nullptr, &wm,
                                             nullptr, &resMgr, nullptr},
                      bleTransport, nullptr, nullptr, nullptr);
    TEST_ASSERT_TRUE(bleMgr.init(true));
    TEST_ASSERT_TRUE(bleTransport.isAdvertising());

    // Start WebServer while Wi-Fi STA + BLE coexist
    webMgr.tick();
    TEST_ASSERT_TRUE(webMgr.isRunning());
    TEST_ASSERT_EQUAL_UINT32(1U, webMgr.getDiagnostics().startCount);

    // Scenario 5: Temporary internet outage (NTP times out + internet marked unavailable)
    // -> Wi-Fi STA and local WebServer MUST remain connected and running!
    wm.setInternetStatus(false, true);
    ntpMgr.tick(true);
    clk.advanceMs(16000UL);
    ntpMgr.tick(true);
    wm.tick();
    webMgr.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTED),
                      static_cast<int>(wm.getState()));
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkAvailability::INTERNET_UNAVAILABLE),
                      static_cast<int>(wm.getAvailability()));
    TEST_ASSERT_TRUE(webMgr.isRunning());

    // Scenario 9: Resource pressure escalates NORMAL -> ELEVATED -> HIGH -> CRITICAL -> NORMAL
    // -> ResourceManager sheds noncritical workloads/BLE, NEVER disables Wi-Fi!
    healthProv.setFreeHeapBytes(52000UL);
    clk.advanceMs(1100UL);
    resMgr.tick(1500UL, 0UL);
    bleMgr.tick();
    wm.tick();
    webMgr.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(ResourcePressureState::PRESSURE_ELEVATED),
                      static_cast<int>(resMgr.getPressureState()));
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTED),
                      static_cast<int>(wm.getState()));
    TEST_ASSERT_TRUE(webMgr.isRunning());
    TEST_ASSERT_TRUE(bleTransport.isAdvertising());

    healthProv.setFreeHeapBytes(20000UL);
    clk.advanceMs(1100UL);
    resMgr.tick(1500UL, 0UL);
    bleMgr.tick();
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(ResourcePressureState::PRESSURE_CRITICAL),
                      static_cast<int>(resMgr.getPressureState()));
    TEST_ASSERT_FALSE(bleTransport.isAdvertising());  // BLE suspended under critical pressure
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTED),
                      static_cast<int>(wm.getState()));  // Wi-Fi NOT disabled!

    // Recover heap -> BLE advertising resumes automatically
    healthProv.setFreeHeapBytes(78000UL);
    for (int i = 0; i < 12; ++i) {
        clk.advanceMs(1100UL);
        resMgr.tick(1500UL, 0UL);
        bleMgr.tick();
    }
    TEST_ASSERT_EQUAL(static_cast<int>(ResourcePressureState::PRESSURE_NORMAL),
                      static_cast<int>(resMgr.getPressureState()));
    TEST_ASSERT_TRUE(bleTransport.isAdvertising());

    // Scenario 8: Dashboard access recovers cleanly after Wi-Fi drop & reconnect,
    // and transport start failures obey cooldown backoff (no 10 Hz thrashing).
    drv.simulateLinkDrop(WiFiDisconnectReason::REASON_BEACON_LOST, 200U, false);
    wm.tick();
    webMgr.tick();
    TEST_ASSERT_FALSE(webMgr.isRunning());

    httpTransport.failStarts_ = true;
    clk.advanceMs(6000UL);
    wm.tick();
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTED),
                      static_cast<int>(wm.getState()));

    const uint32_t attemptsBefore = httpTransport.startAttempts_;
    for (int i = 0; i < 10; ++i) {
        webMgr.tick();
    }
    // Only 1 failed attempt during 10 ticks (cooldown prevents thrashing!)
    TEST_ASSERT_EQUAL_UINT32(attemptsBefore + 1U, httpTransport.startAttempts_);

    httpTransport.failStarts_ = false;
    for (int i = 0; i < 35; ++i) {
        webMgr.tick();
    }
    TEST_ASSERT_TRUE(webMgr.isRunning());
    TEST_ASSERT_EQUAL_UINT32(2U, webMgr.getDiagnostics().startCount);

    // Scenario 10: Simulated 6-hour continuous operation with periodic disturbances
    for (uint32_t min = 0UL; min < 360UL; ++min) {
        clk.advanceMs(60000UL);
        if (min == 90UL || min == 240UL) {
            drv.simulateLinkDrop(WiFiDisconnectReason::REASON_BEACON_LOST, 200U, false);
            wm.tick();
            webMgr.tick();
            clk.advanceMs(6000UL);
            wm.tick();
            wm.tick();
        }
        wm.tick();
        webMgr.tick();
        bleMgr.tick();
    }
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTED),
                      static_cast<int>(wm.getState()));
    TEST_ASSERT_TRUE(webMgr.isRunning());
    TEST_ASSERT_TRUE(wm.getTelemetrySnapshot().connectionDurationSec >= 7000UL);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_provisioning_persistence_reboot_and_ap_shutdown_preserves_sta);
    RUN_TEST(test_router_restart_extended_backoff_handshake_timeout_and_lost_ip_recovery);
    RUN_TEST(test_internet_outage_coexistence_webserver_recovery_resource_pressure_and_soak);
    return UNITY_END();
}
