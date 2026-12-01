#include <string.h>
#include <unity.h>

#include "CaptivePortal.h"
#include "DeviceIdentity.h"
#include "MockBoardHal.h"
#include "MockKeyValueStore.h"
#include "MockWiFiDriver.h"
#include "NetworkConfigStore.h"
#include "ProvisioningManager.h"
#include "WiFiManager.h"

using namespace tankview::provisioning;
using namespace tankview::network;
using namespace tankview::identity;
using namespace tankview::storage;
using namespace tankview::hal;

void setUp() {}
void tearDown() {}

void test_full_provisioning_workflow_verify_before_commit_and_unique_ap_password() {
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
    TEST_ASSERT_TRUE(prov.isActive());
    TEST_ASSERT_TRUE(drv.isSoftApActive());

    // Unique per-device WPA2 password (>= 8 chars) generated and active
    char apPass[16] = {0};
    TEST_ASSERT_TRUE(prov.getActiveApPasswordForGlcd(apPass, sizeof(apPass)));
    TEST_ASSERT_EQUAL_UINT32(10U, strlen(apPass));
    TEST_ASSERT_EQUAL_STRING(apPass, drv.getActiveApPassword());

    // Submit valid candidate via CaptivePortal form payload with session token
    CaptivePortal portal(prov, wm, id);
    char body[160];
    snprintf(body, sizeof(body), "token=%s&ssid=MyHomeWiFi&pass=SuperSecret99",
             prov.getSessionToken());
    TEST_ASSERT_EQUAL(static_cast<int>(ProvisioningRequestStatus::REQ_OK),
                      static_cast<int>(portal.handleConnectFormPayload(body, strlen(body))));
    TEST_ASSERT_EQUAL(static_cast<int>(ProvisioningStage::PROV_VERIFYING_STA),
                      static_cast<int>(prov.getStage()));

    // Tick processes STA GOT_IP -> verifies -> commits to dual-slot NVS!
    wm.tick();
    prov.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(ProvisioningStage::PROV_SUCCEEDED),
                      static_cast<int>(prov.getStage()));
    TEST_ASSERT_TRUE(wm.getConfig().hasStaCredentials);
    TEST_ASSERT_EQUAL_STRING("MyHomeWiFi", wm.getConfig().staSsid);

    // After 15 s confirmation grace window, provisioning AP closes cleanly keeping STA connected!
    clk.advanceMs(16000UL);
    prov.tick();
    TEST_ASSERT_FALSE(prov.isActive());
    TEST_ASSERT_FALSE(drv.isSoftApActive());
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTED),
                      static_cast<int>(wm.getState()));
}

void test_failed_provisioning_preserves_previous_working_credentials() {
    MockClock clk;
    MockKeyValueStore kv;
    kv.init();
    DeviceIdentityService id;
    id.init();
    NetworkConfigStore store(kv);

    // Seed existing working credentials
    NetworkConfiguration good = NetworkConfiguration::createDefault(id.getHostname());
    good.hasStaCredentials    = true;
    strncpy(good.staSsid, "KnownGoodNet", sizeof(good.staSsid) - 1U);
    strncpy(good.staPassword, "GoodPass2026", sizeof(good.staPassword) - 1U);
    store.save(good);

    MockWiFiDriver drv;
    WiFiManager wm(drv, clk, id, store);
    wm.init();

    ProvisioningManager prov(wm, store, id, clk);
    prov.startProvisioning();

    // Candidate fails authentication -> MUST NOT overwrite KnownGoodNet!
    drv.setNextConnectOutcome(MockConnectOutcome::AUTH_FAIL);
    TEST_ASSERT_EQUAL(static_cast<int>(ProvisioningRequestStatus::REQ_OK),
                      static_cast<int>(prov.submitCredentials(prov.getSessionToken(), "BadNet",
                                                              "WrongPassword1")));
    wm.tick();
    prov.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(ProvisioningStage::PROV_FAILED),
                      static_cast<int>(prov.getStage()));
    TEST_ASSERT_EQUAL_STRING("KnownGoodNet", wm.getConfig().staSsid);
    TEST_ASSERT_EQUAL_STRING("GoodPass2026", wm.getConfig().staPassword);
}

void test_provisioning_security_unauthorized_malformed_rate_limit_and_timeout() {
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
    CaptivePortal portal(prov, wm, id);

    prov.startProvisioning();

    // 1. Unauthorized token rejected
    TEST_ASSERT_EQUAL(static_cast<int>(ProvisioningRequestStatus::REQ_UNAUTHORIZED),
                      static_cast<int>(prov.submitCredentials("0000000000000000", "Net1",
                                                              "ValidPass123")));

    // 2. Malformed / short WPA2 password rejected
    TEST_ASSERT_EQUAL(static_cast<int>(ProvisioningRequestStatus::REQ_INVALID_INPUT),
                      static_cast<int>(prov.submitCredentials(prov.getSessionToken(), "Net1",
                                                              "short")));

    // 3. Captive portal strictly rejects pump endpoints!
    TEST_ASSERT_TRUE(CaptivePortal::isAllowedEndpointPath("/"));
    TEST_ASSERT_TRUE(CaptivePortal::isAllowedEndpointPath("/api/prov/connect"));
    TEST_ASSERT_FALSE(CaptivePortal::isAllowedEndpointPath("/api/pump/start"));
    TEST_ASSERT_FALSE(CaptivePortal::isAllowedEndpointPath("/api/relay/on"));

    // 4. Rate limiter blocks excessive requests (> 10/min)
    for (int i = 0; i < 10; ++i) {
        prov.submitCredentials("badtoken00000000", "Net1", "ValidPass123");
    }
    TEST_ASSERT_EQUAL(static_cast<int>(ProvisioningRequestStatus::REQ_RATE_LIMITED),
                      static_cast<int>(prov.submitCredentials(prov.getSessionToken(), "Net1",
                                                              "ValidPass123")));

    // 5. Inactivity timeout automatically shuts down provisioning AP
    clk.advanceMs((tankview::app_config::WIFI_PROVISIONING_IDLE_SEC + 5UL) * 1000UL);
    prov.tick();
    TEST_ASSERT_FALSE(prov.isActive());
    TEST_ASSERT_FALSE(drv.isSoftApActive());
}

void test_captive_portal_html_and_status_json_never_expose_passwords() {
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
    prov.startProvisioning();

    char apPass[16] = {0};
    prov.getActiveApPasswordForGlcd(apPass, sizeof(apPass));

    CaptivePortal portal(prov, wm, id);
    char html[2400];
    TEST_ASSERT_TRUE(portal.renderPortalHtml(html, sizeof(html)) > 200U);
    TEST_ASSERT_NOT_NULL(strstr(html, "192.168.4.1"));
    TEST_ASSERT_NULL(strstr(html, apPass));  // AP password never leaked into portal HTML!

    char json[256];
    TEST_ASSERT_TRUE(portal.renderStatusJson(json, sizeof(json)) > 20U);
    TEST_ASSERT_NULL(strstr(json, apPass));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_full_provisioning_workflow_verify_before_commit_and_unique_ap_password);
    RUN_TEST(test_failed_provisioning_preserves_previous_working_credentials);
    RUN_TEST(test_provisioning_security_unauthorized_malformed_rate_limit_and_timeout);
    RUN_TEST(test_captive_portal_html_and_status_json_never_expose_passwords);
    return UNITY_END();
}
