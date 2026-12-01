#include <unity.h>

#include "DisplayManager.h"
#include "FloatSwitch/FloatSwitchSensor.h"
#include "IndicatorController.h"
#include "MenuManager.h"
#include "MockBoardHal.h"
#include "MockConfigurationStorage.h"
#include "MockGraphicalDisplay.h"
#include "PressureHX710/PressureHx710Sensor.h"
#include "PumpController.h"
#include "ResistiveReed/ResistiveReedSensor.h"
#include "SafetyAuthorizer.h"
#include "SensorConfigurationService.h"
#include "SensorManager.h"
#include "mock/SensorSimulation.h"

using namespace tankview;
using namespace tankview::hal;
using namespace tankview::sensors;
using namespace tankview::sensors::sim;
using namespace tankview::storage;
using namespace tankview::safety;
using namespace tankview::pump;
using namespace tankview::config;
using namespace tankview::display;
using namespace tankview::ui;

void setUp() {}
void tearDown() {}

void test_production_safety_prohibits_physical_relay_and_blocks_simulated_source() {
    MockClock clock;
    MockGpio gpio;
    MockAdc adc;
    MockHx710Bus hx710;
    MockRelay physicalRelay(true, false /* even if relay unlocked, authorizer blocks! */);
    ProductionSafetyAuthorizer prodSafety;

    TankSensorSimulator sim(clock, gpio, adc, hx710);
    sim.setLevelPercent(20.0f);
    sim.applyToHardwareMocks(0U);

    // Real MEASURED float switch with installation verified -> still prohibited in Phase 4 production!
    FloatSwitchSensor fDrv(3U, gpio, clock, MeasurementSource::MEASURED);
    SensorManager sm(clock);
    sm.attachSensors(nullptr, nullptr, &fDrv);
    SensorSystemConfiguration sc = SensorSystemConfiguration::createFactoryDefault();
    sc.installationVerified      = true;
    sm.configure(sc);
    sm.init();

    PumpController pump(physicalRelay, clock, sm, prodSafety, true /* isPhysicalRelay */);
    pump.setInstallationVerified(true);
    PumpConfiguration pcfg     = PumpConfiguration::createSafeDefault();
    pcfg.minRestartIntervalSec = 5UL;
    pump.init(pcfg, PumpMode::MANUAL, 1U);
    clock.advanceMs(6000UL);
    sm.poll();

    const PumpCommandResult res = pump.submitCommand(
        PumpCommand::makeStart(1U, PumpCommandSource::PHYSICAL_BUTTON, clock.millis(), 60UL, true));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpCommandResultCode::SAFETY_LOCKOUT),
                            static_cast<uint8_t>(res.code));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SafetyRejectionReason::PRODUCTION_RELAY_PROHIBITED),
                            static_cast<uint8_t>(pump.getLastSafetyRejection()));
    TEST_ASSERT_FALSE(physicalRelay.isEnergized());

    // Even SimulationSafetyAuthorizer MUST reject isPhysicalRelay == true!
    SimulationSafetyAuthorizer simSafety(true);
    PumpController physPumpWithSimAuth(physicalRelay, clock, sm, simSafety, true);
    physPumpWithSimAuth.setInstallationVerified(true);
    physPumpWithSimAuth.init(pcfg, PumpMode::MANUAL, 1U);
    clock.advanceMs(6000UL);
    const PumpCommandResult res2 = physPumpWithSimAuth.submitCommand(
        PumpCommand::makeStart(2U, PumpCommandSource::PHYSICAL_BUTTON, clock.millis(), 60UL, true));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpCommandResultCode::SAFETY_LOCKOUT),
                            static_cast<uint8_t>(res2.code));
    TEST_ASSERT_FALSE(physicalRelay.isEnergized());
}

void test_glcd_menu_navigation_sensor_selection_confirm_cancel_and_priority_stop() {
    MockClock clock;
    MockGpio gpio;
    MockAdc adc;
    MockHx710Bus hx710;
    MockRelay relay(true, false);
    MockConfigurationStorage storage;
    MockGraphicalDisplay lcd;
    TEST_ASSERT_TRUE(lcd.init());

    IndicatorController indicators(gpio, clock);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(HalStatus::OK),
                            static_cast<uint8_t>(indicators.init()));

    SimulationSafetyAuthorizer safety(true);
    TankSensorSimulator sim(clock, gpio, adc, hx710);
    sim.setLevelPercent(20.0f);
    sim.applyToHardwareMocks(0U);

    PressureHx710Sensor pDrv(1U, hx710, clock, MeasurementSource::MEASURED);
    ResistiveReedSensor rDrv(2U, adc, clock, MeasurementSource::MEASURED);
    FloatSwitchSensor fDrv(3U, gpio, clock, MeasurementSource::MEASURED);
    SensorManager sm(clock);
    sm.attachSensors(&pDrv, &rDrv, &fDrv);

    PumpController pump(relay, clock, sm, safety, false);
    SensorConfigurationService svc(sm, pump, storage, &indicators);
    svc.loadOrApplyFactoryDefaults();
    svc.setInstallationVerified(true);

    MenuManager menu(sm, pump, svc, clock);
    DisplayManager displayMgr(lcd, clock);
    displayMgr.registerScreen(&menu);

    // Home renders Float switch default & hides percentage thresholds in Pump Settings
    TEST_ASSERT_TRUE(displayMgr.tick());
    TEST_ASSERT_TRUE(lcd.hasRenderedTextContaining("Float switch"));
    TEST_ASSERT_FALSE(menu.arePercentageThresholdsVisible());

    // Open Main Menu via SW1 LONG_PRESS -> Navigate to Sensor Settings (index 2) -> Primary Sensor
    menu.onButtonEvent({ButtonId::SW1, ButtonEventType::LONG_PRESS, 100U, 1000U});
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(MenuView::MAIN_MENU),
                            static_cast<uint8_t>(menu.getCurrentView()));
    menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, 200U, 50U});
    menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, 300U, 50U});
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, 400U, 50U});
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(MenuView::SENSOR_SETTINGS),
                            static_cast<uint8_t>(menu.getCurrentView()));

    // Enter Primary Sensor Select
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, 500U, 50U});
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(MenuView::PRIMARY_SENSOR_SELECT),
                            static_cast<uint8_t>(menu.getCurrentView()));

    // Highlight Pressure sensor (index 2), select -> opens Confirmation (default Cancel!)
    menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, 600U, 50U});
    menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, 700U, 50U});
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, 800U, 50U});
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(MenuView::CONFIRMATION),
                            static_cast<uint8_t>(menu.getCurrentView()));
    TEST_ASSERT_FALSE(menu.isConfirmOptionHighlighted());

    // Cancel via SW2 LONG_PRESS -> Primary stays FLOAT_SWITCH
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::LONG_PRESS, 900U, 1000U});
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorType::FLOAT_SWITCH),
                            static_cast<uint8_t>(svc.getPrimarySensor()));

    // Re-select Pressure sensor, toggle SW1 to Confirm, confirm with SW2 -> Primary switches!
    menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, 1000U, 50U});
    menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, 1100U, 50U});
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, 1200U, 50U});
    menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, 1300U, 50U});  // Toggle -> Confirm
    TEST_ASSERT_TRUE(menu.isConfirmOptionHighlighted());
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, 1400U, 50U});  // Confirm!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SensorType::PRESSURE_HX710),
                            static_cast<uint8_t>(svc.getPrimarySensor()));
    TEST_ASSERT_TRUE(menu.arePercentageThresholdsVisible());

    // Verify non-blocking IndicatorController triggered sensor-change tone without delay
    indicators.tick();
    TEST_ASSERT_TRUE(indicators.isBuzzerOn());

    // Verify Priority Software Stop chord works from ANY menu screen immediately
    svc.setPrimarySensor(SensorType::FLOAT_SWITCH);
    clock.advanceMs(70000UL);
    sm.poll();
    pump.submitCommand(PumpCommand::makeSetMode(10U, PumpCommandSource::PHYSICAL_BUTTON, clock.millis(), PumpMode::MANUAL));
    pump.submitCommand(PumpCommand::makeStart(11U, PumpCommandSource::PHYSICAL_BUTTON, clock.millis(), 60UL, true));
    TEST_ASSERT_TRUE(pump.isRelayCommandedOn());

    menu.onButtonEvent({ButtonId::CHORD_SW1_SW2, ButtonEventType::CHORD_PRESS, clock.millis(), 0U});
    TEST_ASSERT_FALSE(pump.isRelayCommandedOn());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PumpStopReason::MANUAL_STOP),
                            static_cast<uint8_t>(pump.getLastStopReason()));
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_production_safety_prohibits_physical_relay_and_blocks_simulated_source);
    RUN_TEST(test_glcd_menu_navigation_sensor_selection_confirm_cancel_and_priority_stop);
    return UNITY_END();
}
