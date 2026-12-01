#include <string.h>
#include <unity.h>

#include "DeviceIdentity.h"
#include "MdnsService.h"
#include "MockBoardHal.h"
#include "MockKeyValueStore.h"
#include "MockWiFiDriver.h"
#include "NetworkConfigStore.h"
#include "WiFiManager.h"

using namespace tankview::network;
using namespace tankview::identity;
using namespace tankview::storage;
using namespace tankview::hal;

void setUp() {}
void tearDown() {}

void test_first_boot_unprovisioned_and_device_identity_and_mdns() {
    MockClock clk;
    MockKeyValueStore kv;
    kv.init();
    DeviceIdentityService id;
    const uint8_t mac[6] = {0x24U, 0x6FU, 0x28U, 0x8FU, 0x32U, 0xA1U};
    id.init(mac);

    TEST_ASSERT_EQUAL_STRING("TV-8F32A1", id.getDeviceId());
    TEST_ASSERT_EQUAL_STRING("tankview-8f32a1", id.getHostname());
    TEST_ASSERT_EQUAL_STRING("TankView-8F32A1", id.getApSsid());
    TEST_ASSERT_TRUE(DeviceIdentityService::isValidHostname("tankview-home-1"));
    TEST_ASSERT_FALSE(DeviceIdentityService::isValidHostname("-bad-host"));
    TEST_ASSERT_FALSE(DeviceIdentityService::isValidHostname("bad host!"));

    NetworkConfigStore store(kv);
    MockWiFiDriver drv;
    WiFiManager wm(drv, clk, id, store);

    const NetworkConfigLoadReport rep = wm.init();
    TEST_ASSERT_FALSE(rep.loaded);
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_UNPROVISIONED),
                      static_cast<int>(wm.getState()));

    // mDNS conflict fallback (-2 suffix) & Phase 9 HTTP hook
    MockMdnsProvider mdnsProv;
    mdnsProv.setFailFirstBegin(true);
    MdnsService mdns(mdnsProv);
    TEST_ASSERT_TRUE(mdns.start(id.getHostname(), id.getDeviceId(), "2.0.0-p8"));
    TEST_ASSERT_TRUE(mdns.isActive());
    TEST_ASSERT_EQUAL_STRING("tankview-8f32a1-2", mdns.getResolvedHostname());
    TEST_ASSERT_TRUE(mdns.advertiseHttpService(443U, true));
}

void test_wifi_modes_connect_auth_fail_timeout_and_dhcp_failure() {
    MockClock clk;
    MockKeyValueStore kv;
    kv.init();
    DeviceIdentityService id;
    id.init();
    NetworkConfigStore store(kv);
    MockWiFiDriver drv;
    WiFiManager wm(drv, clk, id, store);
    wm.init();

    // 1. Successful STA connect via authorized command
    NetworkCommand cmd{};
    cmd.commandId  = 1U;
    cmd.type       = NetworkCommandType::CONNECT_NETWORK;
    cmd.authorized = true;
    strncpy(cmd.ssid, "HomeNet", sizeof(cmd.ssid) - 1U);
    strncpy(cmd.password, "SecretPass123", sizeof(cmd.password) - 1U);
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkCommandResultCode::RES_ACCEPTED),
                      static_cast<int>(wm.executeCommand(cmd).code));
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTED),
                      static_cast<int>(wm.getState()));
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkAvailability::LOCAL_IP_ASSIGNED),
                      static_cast<int>(wm.getAvailability()));

    // 2. AUTH_FAILED stops blind retry loop cleanly
    drv.setNextConnectOutcome(MockConnectOutcome::AUTH_FAIL);
    cmd.commandId = 2U;
    cmd.type      = NetworkCommandType::RECONNECT_NETWORK;
    wm.executeCommand(cmd);
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTION_FAILED),
                      static_cast<int>(wm.getState()));
    TEST_ASSERT_EQUAL(static_cast<int>(WiFiDisconnectReason::REASON_AUTH_FAILED),
                      static_cast<int>(wm.getLastDisconnectReason()));

    // 3. DHCP failure (associated without IP -> timeout reports REASON_DHCP_FAILED)
    drv.setNextConnectOutcome(MockConnectOutcome::DHCP_FAIL);
    cmd.commandId = 3U;
    wm.executeCommand(cmd);
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkAvailability::ASSOCIATED_NO_IP),
                      static_cast<int>(wm.getAvailability()));
    clk.advanceMs(tankview::app_config::WIFI_STA_CONNECT_TIMEOUT_MS + 100UL);
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(WiFiDisconnectReason::REASON_DHCP_FAILED),
                      static_cast<int>(wm.getLastDisconnectReason()));

    // 4. WIFI_DISABLED & ACCESS_POINT & AP_STATION modes
    cmd.type = NetworkCommandType::DISABLE_WIFI;
    wm.executeCommand(cmd);
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_DISABLED), static_cast<int>(wm.getState()));
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkAvailability::RADIO_DISABLED),
                      static_cast<int>(wm.getAvailability()));

    cmd.type       = NetworkCommandType::SET_WIFI_MODE;
    cmd.targetMode = WiFiOperatingMode::ACCESS_POINT;
    wm.executeCommand(cmd);
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_ACCESS_POINT_ACTIVE),
                      static_cast<int>(wm.getState()));
    TEST_ASSERT_TRUE(drv.isSoftApActive());
}

void test_exponential_backoff_reconnection_and_rate_limited_async_scanning() {
    MockClock clk;
    MockKeyValueStore kv;
    kv.init();
    DeviceIdentityService id;
    id.init();
    NetworkConfigStore store(kv);
    MockWiFiDriver drv;
    WiFiManager wm(drv, clk, id, store);
    wm.init();

    // Connect initially
    NetworkCommand cmd{};
    cmd.commandId  = 10U;
    cmd.type       = NetworkCommandType::CONNECT_NETWORK;
    cmd.authorized = true;
    strncpy(cmd.ssid, "OfficeWiFi", sizeof(cmd.ssid) - 1U);
    strncpy(cmd.password, "ValidPass99", sizeof(cmd.password) - 1U);
    wm.executeCommand(cmd);
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTED),
                      static_cast<int>(wm.getState()));

    // Router drops link -> enters RECONNECT_WAIT (5 s base backoff)
    drv.setNextConnectOutcome(MockConnectOutcome::SUCCEED);
    drv.simulateLinkDrop(WiFiDisconnectReason::REASON_BEACON_LOST);
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_RECONNECT_WAIT),
                      static_cast<int>(wm.getState()));

    // Before 5 s -> still waiting
    clk.advanceMs(3000UL);
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_RECONNECT_WAIT),
                      static_cast<int>(wm.getState()));

    // After 5 s -> automatically reconnects cleanly!
    clk.advanceMs(3000UL);
    wm.tick();
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTED),
                      static_cast<int>(wm.getState()));
    TEST_ASSERT_EQUAL_UINT32(1U, wm.getTelemetrySnapshot().reconnectCount);

    // Async scan + rate limiting
    ScannedNetworkInfo mockNets[2] = {
        {"HomeNet", -52, WiFiSecurityType::SEC_WPA2_PSK, 6U, false},
        {"GuestNet", -78, WiFiSecurityType::SEC_WPA2_PSK, 11U, false}};
    drv.setScannedNetworks(mockNets, 2U);

    TEST_ASSERT_EQUAL(static_cast<int>(NetworkCommandResultCode::RES_ACCEPTED),
                      static_cast<int>(wm.requestAsyncScan().code));
    wm.tick();
    ScannedNetworkInfo out[4];
    TEST_ASSERT_EQUAL_UINT32(2U, wm.getCachedScanResults(out, 4U));
    TEST_ASSERT_EQUAL_STRING("HomeNet", out[0].ssid);

    // Immediate second scan MUST be rate-limited!
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkCommandResultCode::RES_REJECTED_RATE_LIMITED),
                      static_cast<int>(wm.requestAsyncScan().code));
}

void test_dual_slot_network_config_corruption_recovery() {
    MockKeyValueStore kv;
    kv.init();
    NetworkConfigStore store(kv);

    NetworkConfiguration c1 = NetworkConfiguration::createDefault("tankview-112233");
    c1.hasStaCredentials    = true;
    strncpy(c1.staSsid, "PrimaryNet", sizeof(c1.staSsid) - 1U);
    strncpy(c1.staPassword, "PasswordOne1", sizeof(c1.staPassword) - 1U);
    TEST_ASSERT_EQUAL(static_cast<int>(StorageResult::SUCCESS), static_cast<int>(store.save(c1)));

    NetworkConfiguration c2 = c1;
    strncpy(c2.staSsid, "UpdatedNet", sizeof(c2.staSsid) - 1U);
    TEST_ASSERT_EQUAL(static_cast<int>(StorageResult::SUCCESS), static_cast<int>(store.save(c2)));

    // Corrupt Slot B (newer slot) -> must cleanly fall back to intact Slot A!
    const uint8_t bad[32] = {0xFF, 0x00, 0xAA, 0x55};
    kv.putBytes(NetworkConfigStore::kKvNamespace, NetworkConfigStore::kSlotBKey, bad, sizeof(bad));

    NetworkConfiguration loaded{};
    const NetworkConfigLoadReport rep = store.load(loaded);
    TEST_ASSERT_TRUE(rep.loaded);
    TEST_ASSERT_TRUE(rep.recoveredFromBackupSlot);
    TEST_ASSERT_EQUAL_STRING("PrimaryNet", loaded.staSsid);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_first_boot_unprovisioned_and_device_identity_and_mdns);
    RUN_TEST(test_wifi_modes_connect_auth_fail_timeout_and_dhcp_failure);
    RUN_TEST(test_exponential_backoff_reconnection_and_rate_limited_async_scanning);
    RUN_TEST(test_dual_slot_network_config_corruption_recovery);
    return UNITY_END();
}
