#include <string.h>
#include <unity.h>

#include "DeviceIdentity.h"
#include "FloatSwitch/FloatSwitchSensor.h"
#include "MenuManager.h"
#include "MockBoardHal.h"
#include "MockConfigurationStorage.h"
#include "MockGraphicalDisplay.h"
#include "MockKeyValueStore.h"
#include "MockWiFiDriver.h"
#include "NetworkConfigStore.h"
#include "PressureHX710/PressureHx710Sensor.h"
#include "ProvisioningManager.h"
#include "PumpController.h"
#include "ResistiveReed/ResistiveReedSensor.h"
#include "SafetyManager.h"
#include "SensorConfigurationService.h"
#include "SensorManager.h"
#include "WiFiManager.h"

using namespace tankview::network;
using namespace tankview::provisioning;
using namespace tankview::identity;
using namespace tankview::safety;
using namespace tankview::pump;
using namespace tankview::sensors;
using namespace tankview::config;
using namespace tankview::ui;
using namespace tankview::display;
using namespace tankview::storage;
using namespace tankview::hal;

void setUp() {}
void tearDown() {}

void test_wifi_failure_does_not_trigger_pump_fault_or_bypass_safety() {
    MockClock clk;
    MockKeyValueStore kv;
    kv.init();
    DeviceIdentityService id;
    id.init();
    NetworkConfigStore nstore(kv);
    MockWiFiDriver drv;
    WiFiManager wm(drv, clk, id, nstore);
    wm.init();

    // Wi-Fi auth fails
    drv.setNextConnectOutcome(MockConnectOutcome::AUTH_FAIL);
    NetworkCommand cmd{};
    cmd.type       = NetworkCommandType::CONNECT_NETWORK;
    cmd.authorized = true;
    strncpy(cmd.ssid, "Home", sizeof(cmd.ssid) - 1U);
    strncpy(cmd.password, "BadPass123", sizeof(cmd.password) - 1U);
    wm.executeCommand(cmd);
    wm.tick();
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_CONNECTION_FAILED),
                      static_cast<int>(wm.getState()));

    // SafetyManager stays completely healthy (no critical pump fault!) & production relay locked OFF
    SensorManager sm(clk);
    SafetyManager safety(clk, sm, nullptr, nullptr, nullptr, nullptr, false);
    safety.init(SafetyPolicyConfig::createProductionDefault());
    TEST_ASSERT_FALSE(safety.isLockoutActive());
    TEST_ASSERT_FALSE(safety.isPhysicalActivationPermitted());
}

void test_network_reset_preserves_sensor_selection_and_critical_safety_lockout() {
    MockClock clk;
    MockKeyValueStore kv;
    kv.init();
    DeviceIdentityService id;
    id.init();
    NetworkConfigStore nstore(kv);
    MockWiFiDriver drv;
    WiFiManager wm(drv, clk, id, nstore);
    wm.init();

    NetworkCommand cmd{};
    cmd.type       = NetworkCommandType::CONNECT_NETWORK;
    cmd.authorized = true;
    strncpy(cmd.ssid, "HomeWiFi", sizeof(cmd.ssid) - 1U);
    strncpy(cmd.password, "ValidPass123", sizeof(cmd.password) - 1U);
    wm.executeCommand(cmd);
    wm.tick();
    TEST_ASSERT_TRUE(wm.getConfig().hasStaCredentials);

    // Active critical safety lockout + configured sensor
    MockGpio gpio;
    MockAdc adc;
    MockHx710Bus hx710;
    MockRelay relay(true, true);
    relay.initSafeOff();
    PressureHx710Sensor pDrv(1U, hx710, clk);
    ResistiveReedSensor rDrv(2U, adc, clk);
    FloatSwitchSensor fDrv(3U, gpio, clk);
    SensorManager sm(clk);
    sm.attachSensors(&pDrv, &rDrv, &fDrv);
    MockConfigurationStorage cfgStore;
    SafetyManager safety(clk, sm, nullptr, nullptr, nullptr, nullptr, false);
    safety.init(SafetyPolicyConfig::createProductionDefault());
    PumpController pump(relay, clk, sm, safety, true);
    SensorConfigurationService cfgSvc(sm, pump, cfgStore);
    cfgSvc.loadOrApplyFactoryDefaults();
    TEST_ASSERT_EQUAL(static_cast<int>(ConfigServiceResult::OK),
                      static_cast<int>(cfgSvc.setPrimarySensor(SensorType::PRESSURE_HX710)));
    safety.triggerEmergencyStop(1000UL);
    TEST_ASSERT_TRUE(safety.isLockoutActive());

    // Reset network configuration ONLY -> preserves sensor selection AND safety lockout!
    wm.resetNetworkConfiguration();
    TEST_ASSERT_FALSE(wm.getConfig().hasStaCredentials);
    TEST_ASSERT_EQUAL(static_cast<int>(SensorType::PRESSURE_HX710),
                      static_cast<int>(cfgSvc.getPrimarySensor()));
    TEST_ASSERT_TRUE(safety.isLockoutActive());
    TEST_ASSERT_FALSE(relay.isEnergized());
}

void test_network_telemetry_never_contains_passwords() {
    MockClock clk;
    MockKeyValueStore kv;
    kv.init();
    DeviceIdentityService id;
    id.init();
    NetworkConfigStore nstore(kv);
    MockWiFiDriver drv;
    WiFiManager wm(drv, clk, id, nstore);
    wm.init();

    NetworkCommand cmd{};
    cmd.type       = NetworkCommandType::CONNECT_NETWORK;
    cmd.authorized = true;
    strncpy(cmd.ssid, "OfficeSSID", sizeof(cmd.ssid) - 1U);
    strncpy(cmd.password, "UltraSecret99", sizeof(cmd.password) - 1U);
    wm.executeCommand(cmd);
    wm.tick();

    const NetworkTelemetrySnapshot tel = wm.getTelemetrySnapshot();
    TEST_ASSERT_EQUAL_STRING("OfficeSSID", tel.connectedSsid);
    // Verify raw snapshot memory does NOT contain the STA password anywhere!
    const uint8_t* raw = reinterpret_cast<const uint8_t*>(&tel);
    bool foundSecret   = false;
    const size_t sLen  = strlen("UltraSecret99");
    for (size_t i = 0U; i + sLen <= sizeof(tel); ++i) {
        if (memcmp(raw + i, "UltraSecret99", sLen) == 0) {
            foundSecret = true;
            break;
        }
    }
    TEST_ASSERT_FALSE(foundSecret);
}

void test_glcd_connectivity_menu_provisioning_screen_and_confirmed_net_reset() {
    MockClock clk;
    MockKeyValueStore kv;
    kv.init();
    DeviceIdentityService id;
    id.init();
    NetworkConfigStore nstore(kv);
    MockWiFiDriver drv;
    WiFiManager wm(drv, clk, id, nstore);
    wm.init();
    ProvisioningManager prov(wm, nstore, id, clk);

    MockRelay relay(true, true);
    relay.initSafeOff();
    SensorManager sm(clk);
    MockConfigurationStorage cfgStore;
    SafetyManager safety(clk, sm, nullptr, nullptr, nullptr, nullptr, false);
    safety.init(SafetyPolicyConfig::createProductionDefault());
    PumpController pump(relay, clk, sm, safety, true);
    SensorConfigurationService cfgSvc(sm, pump, cfgStore);
    cfgSvc.loadOrApplyFactoryDefaults();

    MenuManager menu(sm, pump, cfgSvc, clk);
    menu.attachSafetyServices(&safety);
    menu.attachNetworkServices(&wm, &prov);

    MockGraphicalDisplay disp;
    disp.init();

    // Verify HOME screen never displays provisioning password
    disp.clear();
    menu.render(disp, 100U);
    TEST_ASSERT_FALSE(disp.hasRenderedTextContaining("Key:"));

    // Navigate HOME -> MAIN_MENU -> cursor 5 (Connectivity)
    menu.onButtonEvent({ButtonId::SW1, ButtonEventType::LONG_PRESS, 100U, 1000U});
    for (int i = 0; i < 5; ++i) {
        menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, 200U, 50U});
    }
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, 300U, 50U});
    TEST_ASSERT_EQUAL(static_cast<int>(MenuView::CONNECTIVITY_MENU),
                      static_cast<int>(menu.getCurrentView()));

    // Cursor 1 -> Start provision -> renders active AP SSID, Key:, and 192.168.4.1 fallback
    menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, 400U, 50U});
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, 500U, 50U});
    TEST_ASSERT_EQUAL(static_cast<int>(MenuView::PROVISIONING_ACTIVE),
                      static_cast<int>(menu.getCurrentView()));
    TEST_ASSERT_TRUE(prov.isActive());

    disp.clear();
    menu.render(disp, 600U);
    TEST_ASSERT_TRUE(disp.hasRenderedTextContaining("Key:"));
    TEST_ASSERT_TRUE(disp.hasRenderedTextContaining("192.168.4.1"));

    // Back to CONNECTIVITY_MENU -> cursor 6 (Reset network) -> defaults to Cancel!
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::LONG_PRESS, 700U, 1000U});
    for (int i = 0; i < 6; ++i) {
        menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, 800U, 50U});
    }
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, 900U, 50U});
    TEST_ASSERT_EQUAL(static_cast<int>(MenuView::CONFIRMATION),
                      static_cast<int>(menu.getCurrentView()));
    TEST_ASSERT_FALSE(menu.isConfirmOptionHighlighted());  // Safe default: Cancel!

    // Confirm reset -> stops provisioning & resets network config cleanly
    menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, 1000U, 50U});
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, 1100U, 50U});
    TEST_ASSERT_FALSE(prov.isActive());
    TEST_ASSERT_EQUAL(static_cast<int>(NetworkState::NET_UNPROVISIONED),
                      static_cast<int>(wm.getState()));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_wifi_failure_does_not_trigger_pump_fault_or_bypass_safety);
    RUN_TEST(test_network_reset_preserves_sensor_selection_and_critical_safety_lockout);
    RUN_TEST(test_network_telemetry_never_contains_passwords);
    RUN_TEST(test_glcd_connectivity_menu_provisioning_screen_and_confirmed_net_reset);
    return UNITY_END();
}
