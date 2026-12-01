#include <unity.h>

#include "FloatSwitch/FloatSwitchSensor.h"
#include "IndicatorController.h"
#include "MenuManager.h"
#include "MockBoardHal.h"
#include "MockConfigurationStorage.h"
#include "MockGraphicalDisplay.h"
#include "MockSystemHealthProvider.h"
#include "PumpController.h"
#include "SafetyManager.h"
#include "SensorConfigurationService.h"
#include "SensorManager.h"
#include "SystemHealthMonitor.h"

using namespace tankview;
using namespace tankview::hal;
using namespace tankview::display;
using namespace tankview::sensors;
using namespace tankview::pump;
using namespace tankview::safety;
using namespace tankview::fault;
using namespace tankview::storage;
using namespace tankview::config;
using namespace tankview::syshealth;
using namespace tankview::ui;

void setUp() {}
void tearDown() {}

void test_glcd_critical_fault_priority_inspection_ack_mute_and_confirmed_reset() {
    MockClock                clock;
    MockGpio                 gpio;
    MockRelay                relay(true, false);
    MockSystemHealthProvider prov;
    SystemHealthMonitor      sysHealth(prov, clock, nullptr);
    IndicatorController      ind(gpio, clock);
    MockConfigurationStorage storage;
    MockGraphicalDisplay     disp;

    FloatSwitchSensor        flt(3U, gpio, clock, MeasurementSource::SIMULATED);
    SensorManager            sm(clock);
    SafetyManager            safe(clock, sm, &sysHealth, nullptr, nullptr, nullptr, true);
    PumpController           pc(relay, clock, sm, safe, false);
    SensorConfigurationService cfg(sm, pc, storage, &ind);
    MenuManager              menu(sm, pc, cfg, clock);

    sysHealth.init();
    ind.init();
    disp.init();
    sm.attachSensors(nullptr, nullptr, &flt);
    safe.init(SafetyPolicyConfig::createSimulationDefault());
    safe.setImmediateShutdownHandler(
        [](void* ctx, const char* reason) {
            static_cast<PumpController*>(ctx)->emergencyStop(PumpCommandSource::SAFETY_MANAGER,
                                                             reason);
        },
        &pc);
    cfg.loadOrApplyFactoryDefaults();
    menu.attachSafetyServices(&safe, &ind);

    // Normal boot renders HOME
    menu.render(disp, clock.millis());
    TEST_ASSERT_EQUAL(MenuView::HOME, menu.getCurrentView());

    // Trigger emergency stop -> critical alert MUST preempt HOME screen!
    safe.triggerEmergencyStop(clock.millis());
    menu.render(disp, clock.millis());
    TEST_ASSERT_EQUAL(MenuView::CRITICAL_FAULT_ALERT, menu.getCurrentView());
    TEST_ASSERT_TRUE(menu.isCriticalAlertTakingPriority());

    // SW1 short inspects ACTIVE_FAULTS without clearing the fault!
    menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, clock.millis(), 50U});
    TEST_ASSERT_EQUAL(MenuView::ACTIVE_FAULTS, menu.getCurrentView());
    TEST_ASSERT_TRUE(safe.isLockoutActive());

    // SW2 selects fault -> FAULT_DETAIL without clearing
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, clock.millis(), 50U});
    TEST_ASSERT_EQUAL(MenuView::FAULT_DETAIL, menu.getCurrentView());
    TEST_ASSERT_TRUE(safe.isLockoutActive());

    // SW2 on FAULT_DETAIL acknowledges & mutes buzzer, STILL locked out!
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, clock.millis(), 50U});
    TEST_ASSERT_TRUE(ind.isAudibleMuted());
    TEST_ASSERT_TRUE(safe.isLockoutActive());
    TEST_ASSERT_TRUE(safe.getFaultManager().findActiveByCode(FaultCode::EMERGENCY_STOP_ACTIVE)->acknowledged);

    // Navigate back to SAFETY_MENU -> select Reset fault (idx 6) -> opens CONFIRMATION (Cancel default!)
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::LONG_PRESS, clock.millis(), 1000U});  // ACTIVE_FAULTS
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::LONG_PRESS, clock.millis(), 1000U});  // SAFETY_MENU
    TEST_ASSERT_EQUAL(MenuView::SAFETY_MENU, menu.getCurrentView());
    for (int i = 0; i < 6; ++i) {
        menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, clock.millis(), 50U});
    }
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, clock.millis(), 50U});
    TEST_ASSERT_EQUAL(MenuView::CONFIRMATION, menu.getCurrentView());
    TEST_ASSERT_FALSE(menu.isConfirmOptionHighlighted());  // Safe default: Cancel

    // Pressing SW2 without toggling cancels reset (no accidental safety bypass!)
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, clock.millis(), 50U});
    TEST_ASSERT_TRUE(safe.isLockoutActive());

    // Open confirmation again, toggle to Confirm, and execute reset
    for (int i = 0; i < 6; ++i) {
        menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, clock.millis(), 50U});
    }
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, clock.millis(), 50U});
    TEST_ASSERT_EQUAL(MenuView::CONFIRMATION, menu.getCurrentView());
    menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, clock.millis(), 50U});  // Confirm
    TEST_ASSERT_TRUE(menu.isConfirmOptionHighlighted());
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, clock.millis(), 50U});  // Execute
    TEST_ASSERT_FALSE(safe.isLockoutActive());
    TEST_ASSERT_FALSE(relay.isEnergized());  // Reset NEVER directly starts pump!
}

void test_indicator_priority_and_mute_preserves_critical_red_led() {
    MockClock           clock;
    MockGpio            gpio;
    IndicatorController ind(gpio, clock);
    ind.init();

    // Verify priority ordering
    TEST_ASSERT_TRUE(IndicatorController::patternPriority(IndicatorPattern::FAULT_LOCKOUT) >
                     IndicatorController::patternPriority(IndicatorPattern::CRITICAL_FAULT));
    TEST_ASSERT_TRUE(IndicatorController::patternPriority(IndicatorPattern::CRITICAL_FAULT) >
                     IndicatorController::patternPriority(IndicatorPattern::WARNING));

    // Normal: green steady
    ind.setBasePattern(IndicatorPattern::NORMAL_OK);
    ind.tick();
    TEST_ASSERT_TRUE(ind.isGreenLedOn());
    TEST_ASSERT_FALSE(ind.isRedLedOn());
    TEST_ASSERT_FALSE(ind.isBuzzerOn());

    // Lockout: Red steady + buzzer active
    clock.setMillis(50U);
    ind.setBasePattern(IndicatorPattern::FAULT_LOCKOUT);
    ind.tick();
    TEST_ASSERT_TRUE(ind.isRedLedOn());
    TEST_ASSERT_FALSE(ind.isGreenLedOn());
    TEST_ASSERT_TRUE(ind.isBuzzerOn());

    // Muting buzzer silences GPIO13, while Red steady LED stays ON!
    ind.muteAudibleAlarm(60000UL);
    ind.tick();
    TEST_ASSERT_FALSE(ind.isBuzzerOn());
    TEST_ASSERT_TRUE(ind.isRedLedOn());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_glcd_critical_fault_priority_inspection_ack_mute_and_confirmed_reset);
    RUN_TEST(test_indicator_priority_and_mute_preserves_critical_red_led);
    return UNITY_END();
}
