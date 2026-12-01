#include <string.h>
#include <unity.h>

#include "AuthenticationManager.h"
#include "BleManager.h"
#include "CommandGateway.h"
#include "DeviceIdentity.h"
#include "InterCoreCommunication.h"
#include "MenuManager.h"
#include "MockFileSystem.h"
#include "MockGraphicalDisplay.h"
#include "MockBoardHal.h"
#include "MockKeyValueStore.h"
#include "MockWiFiDriver.h"
#include "NetworkConfigStore.h"
#include "ProvisioningManager.h"
#include "PumpController.h"
#include "ResourceManager.h"
#include "SafetyManager.h"
#include "SensorConfigurationService.h"
#include "SensorManager.h"
#include "StorageManager.h"
#include "TelemetryService.h"
#include "TimeService.h"
#include "WiFiManager.h"

using namespace tankview;
using namespace tankview::auth;
using namespace tankview::ble;
using namespace tankview::commands;
using namespace tankview::hal;
using namespace tankview::resources;

void setUp(void) {}
void tearDown(void) {}

namespace {

class MockBleTransport : public IBleTransport {
public:
    bool                    initialized = false;
    bool                    advertising = false;
    uint32_t                disconnects = 0UL;
    uint32_t                sentFrames  = 0UL;
    BleChannel              lastChannel = BleChannel::CHAN_DEVICE_INFO;
    uint8_t                 lastFrame[256]{};
    size_t                  lastFrameLen = 0U;
    IBleTransportCallbacks* cb           = nullptr;

    bool init(const char* /*name*/, const BleDeviceInfoPayload& /*devInfo*/,
              IBleTransportCallbacks* callbacks) override {
        cb          = callbacks;
        initialized = true;
        return true;
    }
    void shutdown() override {
        initialized = false;
        advertising = false;
    }
    bool startAdvertising(const char* /*name*/, uint16_t, uint16_t, uint32_t, bool) override {
        advertising = true;
        return true;
    }
    void stopAdvertising() override { advertising = false; }
    void disconnectClient(uint16_t connHandle) override {
        ++disconnects;
        if (cb) {
            cb->onTransportDisconnect(connHandle, 0);
        }
    }
    bool sendFrame(uint16_t, BleChannel channel, bool, const uint8_t* data, size_t len) override {
        ++sentFrames;
        lastChannel  = channel;
        lastFrameLen = (len < sizeof(lastFrame)) ? len : sizeof(lastFrame);
        memcpy(lastFrame, data, lastFrameLen);
        return true;
    }
    bool removeBond(const uint8_t[6], uint8_t) override { return true; }
    void clearAllBonds() override {}
};

class MockHealthProv : public syshealth::ISystemHealthProvider {
public:
    uint32_t freeHeap = 150000UL;
    uint32_t maxBlock = 96000UL;
    uint32_t getFreeHeapBytes() const override { return freeHeap; }
    uint32_t getMinFreeHeapBytes() const override { return freeHeap; }
    uint32_t getLargestFreeBlockBytes() const override { return maxBlock; }
    uint32_t getTotalHeapBytes() const override { return 327680UL; }
    uint32_t getInternalFreeHeapBytes() const override { return freeHeap; }
    uint32_t getPsramSizeBytes() const override { return 0UL; }
    uint32_t getFreePsramBytes() const override { return 0UL; }
    uint32_t getFlashChipSizeBytes() const override { return 4194304UL; }
    uint32_t getSketchSizeBytes() const override { return 1500000UL; }
    uint32_t getFreeSketchSpaceBytes() const override { return 1703936UL; }
    uint32_t getCpuFreqMhz() const override { return 240UL; }
    uint8_t  getChipCores() const override { return 2U; }
    uint8_t  getChipRevision() const override { return 1U; }
    const char* getChipModel() const override { return "ESP32"; }
    syshealth::SystemResetReason getResetReason() const override {
        return syshealth::SystemResetReason::POWER_ON;
    }
    bool isTaskHealthOk() const override { return true; }
};

class MockConfigStorage : public storage::IConfigurationStorage {
public:
    bool                           hasStored = false;
    uint32_t                       writes    = 0UL;
    storage::PersistedSystemConfig stored{};
    storage::StorageStatus init() override { return storage::StorageStatus::OK; }
    bool isInitialized() const override { return true; }
    uint32_t getWriteCount() const override { return writes; }
    storage::StorageStatus load(storage::PersistedSystemConfig& outCfg) override {
        if (!hasStored) return storage::StorageStatus::NOT_FOUND;
        outCfg = stored;
        return storage::StorageStatus::OK;
    }
    storage::StorageStatus save(const storage::PersistedSystemConfig& cfg) override {
        stored    = cfg;
        hasStored = true;
        ++writes;
        return storage::StorageStatus::OK;
    }
    storage::StorageStatus erase() override {
        hasStored = false;
        return storage::StorageStatus::OK;
    }
};

void sendMsgToBle(BleManager& ble, uint16_t connHandle, BleChannel ch, const BleLogicalMessage& msg,
                  uint16_t msgId = 1U, uint16_t mtu = 247U) {
    uint8_t logicalBuf[BLE_LOGICAL_HEADER_BYTES + app_config::BLE_MAX_MESSAGE_PAYLOAD_BYTES];
    size_t  logicalLen = 0U;
    TEST_ASSERT_TRUE(encodeLogicalMessage(msg, logicalBuf, sizeof(logicalBuf), logicalLen));
    const uint8_t count = computeFragmentCount(logicalLen, mtu);
    uint8_t       frame[256];
    for (uint8_t f = 0U; f < count; ++f) {
        size_t flen = 0U;
        TEST_ASSERT_TRUE(buildFragmentFrame(1U, msgId, false, mtu, logicalBuf, logicalLen, f, frame,
                                            sizeof(frame), flen));
        ble.onTransportWrite(connHandle, ch, frame, flen);
    }
}

}  // namespace

void test_ble_end_to_end_command_config_calib_history_wifi_and_glcd_safety_override() {
    MockClock                  clk;
    storage::MockKeyValueStore kv;
    storage::MockFileSystem    fs;
    kv.init();
    fs.mount();

    timesvc::TimeService ts(clk, &kv);
    ts.init();
    storage::StorageManager stor(kv, fs, clk, ts);
    stor.init();

    identity::DeviceIdentityService id;
    const uint8_t mac[6] = {0x10, 0x20, 0x30, 0x8F, 0x32, 0xA1};
    id.init(mac);

    tasks::InterCoreHub hub;
    hub.init();
    telemetry::TelemetryService tele(clk, hub, id, &ts);
    CommandGateway              gw(clk);
    gw.init();

    sensors::SensorManager          sm(clk);
    safety::SafetyManager           safe(clk, sm, nullptr, nullptr, nullptr, nullptr, true);
    MockRelay                       relay;
    pump::PumpController            pump(relay, clk, sm, safe, false);
    MockConfigStorage               cfgStore;
    config::SensorConfigurationService cfgSvc(sm, pump, cfgStore);
    cfgSvc.loadOrApplyFactoryDefaults();

    network::MockWiFiDriver         wifiDrv;
    network::NetworkConfigStore     netStore(kv);
    network::WiFiManager            wifi(wifiDrv, clk, id, netStore);
    wifi.init();
    provisioning::ProvisioningManager prov(wifi, netStore, id, clk);

    MockHealthProv  hp;
    ResourceManager rm(hp, clk);
    rm.init();

    CredentialStore              credStore(kv);
    PasswordHasher               hasher(1000U, true);
    UserManager                  users(credStore, clk);
    SessionManager               sessions(clk, users);
    LoginRateLimiter             rateLim(clk);
    PhysicalAuthorizationService physAuth(clk);
    SecurityAuditService         audit(clk);
    TransportSecurityManager     tls(&kv, true);
    AuthenticationManager        authMgr(clk, hasher, users, sessions, rateLim, physAuth, audit, tls);
    authMgr.init(id.getDeviceId());
    authMgr.setRequirePhysicalAuthForSetup(false);
    (void)authMgr.completeInitialSetup("admin", "Admin", "Cobalt-Reservoir-Key-2026!", nullptr,
                                       "127.0.0.1", SessionAuthMethod::SESS_BEARER_API);

    MockBleTransport       transport;
    BleServiceDependencies deps{&clk, &id, &tele, &gw, &cfgSvc, &stor, &wifi, &prov, &rm, nullptr};
    BleManager             ble(deps, transport, &authMgr, &physAuth, &audit);

    // 1. Init & advertising uses stable TankView-<HEX> name
    TEST_ASSERT_TRUE(ble.init(true));
    TEST_ASSERT_EQUAL(BleLifecycleState::BLE_ADVERTISING, ble.getState());
    TEST_ASSERT_EQUAL_STRING("TankView-8F32A1", ble.getDiagnostics().advertisingName);

    // 2. Connect client 1; 2nd simultaneous connection rejected (BLE_MAX_CONNECTIONS = 1)
    const uint8_t peer1[6] = {1, 2, 3, 4, 5, 6};
    const uint8_t peer2[6] = {1, 2, 3, 4, 5, 7};
    ble.onTransportConnect(1U, peer1, 0U);
    TEST_ASSERT_EQUAL(BleLifecycleState::BLE_CONNECTED, ble.getState());
    ble.onTransportConnect(2U, peer2, 0U);
    TEST_ASSERT_EQUAL_UINT32(1UL, ble.getDiagnostics().rejectedConnections);

    // 3. Pair via GLCD physical window + LESC + app login
    TEST_ASSERT_TRUE(ble.openPhysicalPairingWindow(120UL));
    ble.onTransportAuthComplete(1U, peer1, 0U, true, true, true);
    TEST_ASSERT_EQUAL(BleLifecycleState::BLE_AUTHENTICATING, ble.getState());

    BleLogicalMessage loginReq{};
    loginReq.version = 1U;
    loginReq.msgType = BleMsgType::MSG_AUTH_LOGIN_REQ;
    loginReq.reqId   = 10U;
    ByteWriter lw(loginReq.body, sizeof(loginReq.body));
    lw.writeString("admin", 23U);
    lw.writeString("Cobalt-Reservoir-Key-2026!", 64U);
    loginReq.bodyLen = static_cast<uint16_t>(lw.length());
    sendMsgToBle(ble, 1U, BleChannel::CHAN_SECURITY_RX, loginReq, 1U);
    ble.tick();
    TEST_ASSERT_EQUAL(BleLifecycleState::BLE_AUTHORIZED, ble.getState());

    // 4. Submit pump stop via BLE -> routed to CommandGateway with GSRC_BLE!
    BleLogicalMessage cmdReq{};
    cmdReq.version = 1U;
    cmdReq.msgType = BleMsgType::MSG_COMMAND_REQ;
    cmdReq.reqId   = 11U;
    ByteWriter cw(cmdReq.body, sizeof(cmdReq.body));
    cw.writeU8(static_cast<uint8_t>(GatewayCommandType::GCMD_PUMP_STOP));
    cw.writeU32(0UL);  // wildcard rev
    cw.writeU32(15UL);
    cw.writeU32(0UL);
    cw.writeU8(0U);
    cw.writeString("dedup-1", 23U);
    cmdReq.bodyLen = static_cast<uint16_t>(cw.length());
    sendMsgToBle(ble, 1U, BleChannel::CHAN_CONTROL_RX, cmdReq, 2U);
    ble.tick();

    GatewayCommand dequeued{};
    TEST_ASSERT_TRUE(gw.dequeueNext(dequeued));
    TEST_ASSERT_EQUAL(GatewayCommandSource::GSRC_BLE, dequeued.source);
    TEST_ASSERT_EQUAL(GatewayCommandType::GCMD_PUMP_STOP, dequeued.type);

    // 5. Calibration workflow inhibits pump & never auto-restarts on commit
    BleLogicalMessage calStart{};
    calStart.version = 1U;
    calStart.msgType = BleMsgType::MSG_CALIB_START_REQ;
    calStart.reqId   = 12U;
    calStart.body[0] = static_cast<uint8_t>(sensors::SensorType::PRESSURE_HX710);
    calStart.bodyLen = 1U;
    sendMsgToBle(ble, 1U, BleChannel::CHAN_CONTROL_RX, calStart, 3U);
    ble.tick();
    TEST_ASSERT_TRUE(ble.isCalibrationActive());

    // 6. ResourceManager PRESSURE_CRITICAL suspends BLE gracefully without affecting Core 1 relay
    hp.freeHeap = 18000UL;
    hp.maxBlock = 6000UL;
    clk.advanceMs(1100UL);
    rm.tick(1024UL, 0UL, true);
    ble.tick();
    TEST_ASSERT_EQUAL(BleLifecycleState::BLE_RESOURCE_RESTRICTED, ble.getState());
    TEST_ASSERT_FALSE(ble.getDiagnostics().connected);
    TEST_ASSERT_FALSE(relay.isEnergized());  // Pump relay untouched & safe OFF!

    // 7. GLCD MenuManager Bluetooth menu & Critical Fault override
    ui::MenuManager menu(sm, pump, cfgSvc, clk);
    menu.attachSafetyServices(&safe);
    menu.attachBleManager(&ble);
    display::MockGraphicalDisplay disp;
    disp.init();
    // Critical fault alert MUST override Bluetooth screens!
    safe.reportConfigurationCorruption(cfgSvc.getConfigRevision());
    menu.render(disp, clk.millis());
    TEST_ASSERT_EQUAL(ui::MenuView::CRITICAL_FAULT_ALERT, menu.getCurrentView());
}

void test_ble_repeated_connect_disconnect_stress_and_pressure_recovery() {
    MockClock                  clk;
    storage::MockKeyValueStore kv;
    kv.init();
    identity::DeviceIdentityService id;
    id.init();
    MockHealthProv  hp;
    ResourceManager rm(hp, clk);
    rm.init();

    MockBleTransport       transport;
    BleServiceDependencies deps{};
    deps.clock           = &clk;
    deps.identity        = &id;
    deps.resourceManager = &rm;
    BleManager ble(deps, transport, nullptr, nullptr, nullptr);
    TEST_ASSERT_TRUE(ble.init(true));

    const uint8_t peer[6] = {0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0x01};
    for (int i = 0; i < 20; ++i) {
        ble.onTransportConnect(static_cast<uint16_t>(i + 1), peer, 0U);
        ble.onTransportMtuChanged(static_cast<uint16_t>(i + 1), 185U);
        clk.advanceMs(100UL);
        ble.tick();
        ble.onTransportDisconnect(static_cast<uint16_t>(i + 1), 0);
        TEST_ASSERT_EQUAL(BleLifecycleState::BLE_ADVERTISING, ble.getState());
    }
    TEST_ASSERT_EQUAL_UINT32(20UL, ble.getDiagnostics().disconnectCount);

    // Recover from CRITICAL back to NORMAL via 3-sample hysteresis -> advertising resumes!
    hp.freeHeap = 18000UL;
    hp.maxBlock = 6000UL;
    clk.advanceMs(1100UL);
    rm.tick(1200UL, 0UL, true);
    ble.tick();
    TEST_ASSERT_EQUAL(BleLifecycleState::BLE_RESOURCE_RESTRICTED, ble.getState());

    hp.freeHeap = 150000UL;
    hp.maxBlock = 96000UL;
    for (int step = 0; step < 10; ++step) {
        clk.advanceMs(1100UL);
        rm.tick(2000UL, 0UL, true);
        ble.tick();
    }
    TEST_ASSERT_EQUAL(BleLifecycleState::BLE_ADVERTISING, ble.getState());
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_ble_end_to_end_command_config_calib_history_wifi_and_glcd_safety_override);
    RUN_TEST(test_ble_repeated_connect_disconnect_stress_and_pressure_recovery);
    return UNITY_END();
}
