#include <unity.h>

#include "ButtonManager.h"
#include "DisplayManager.h"
#include "HardwareCapabilityRegistry.h"
#include "HardwareInitManager.h"
#include "MockBoardHal.h"
#include "MockGraphicalDisplay.h"
#include "Phase2DemoScreen.h"
#include "app_config.h"
#include "board_config.h"
#include "version.h"

using namespace tankview;
using namespace tankview::hal;
using namespace tankview::display;

namespace {

// Minimal stub screen used strictly to verify DisplayManager multi-screen navigation,
// dirty-skipping, and structured button action routing.
class TestStubScreen : public IDisplayScreen {
public:
    TestStubScreen(ScreenId id, const char* title, bool dirtyInitially = true)
        : id_(id),
          title_(title),
          dirty_(dirtyInitially),
          renderCount_(0U),
          buttonEventCount_(0U),
          nextAction_(DisplayNavAction::NONE) {}

    ScreenId getId() const override { return id_; }
    const char* getTitle() const override { return title_; }

    void onEnter() override { dirty_ = true; }

    bool needsRedraw(TimeMs nowMs) const override {
        (void)nowMs;
        return dirty_;
    }

    void render(IGraphicalDisplay& display, TimeMs nowMs) override {
        (void)nowMs;
        display.setFont(DisplayFont::MEDIUM);
        display.drawText(0, 12, title_);
        ++renderCount_;
        dirty_ = false;
    }

    DisplayNavAction onButtonEvent(const ButtonEvent& event) override {
        lastEvent_ = event;
        ++buttonEventCount_;
        return nextAction_;
    }

    void setDirty(bool dirty) { dirty_ = dirty; }
    void setNextAction(DisplayNavAction action) { nextAction_ = action; }
    uint32_t getRenderCount() const { return renderCount_; }
    uint32_t getButtonEventCount() const { return buttonEventCount_; }
    ButtonEvent getLastEvent() const { return lastEvent_; }

private:
    ScreenId         id_;
    const char*      title_;
    bool             dirty_;
    uint32_t         renderCount_;
    uint32_t         buttonEventCount_;
    DisplayNavAction nextAction_;
    ButtonEvent      lastEvent_{ButtonId::SW1, ButtonEventType::NONE, 0U, 0U};
};

}  // namespace

void setUp() {}
void tearDown() {}

// 1. Confirmed board configuration & bus separation invariants
void test_board_config_confirmed_lcd_and_buttons() {
    TEST_ASSERT_EQUAL_INT8(21, board_config::LCD_SDA_PIN);
    TEST_ASSERT_EQUAL_INT8(22, board_config::LCD_SCL_PIN);
    TEST_ASSERT_EQUAL_UINT32(100000UL, board_config::I2C_FREQUENCY);
    TEST_ASSERT_EQUAL_UINT16(128U, board_config::LCD_WIDTH_PX);
    TEST_ASSERT_EQUAL_UINT16(64U, board_config::LCD_HEIGHT_PX);
    TEST_ASSERT_EQUAL_UINT16(1024U, board_config::LCD_FRAMEBUFFER_SIZE);
    TEST_ASSERT_EQUAL_STRING("Surenoo", board_config::LCD_MANUFACTURER);
    TEST_ASSERT_EQUAL_STRING("ST7567", board_config::LCD_CONTROLLER);
    TEST_ASSERT_EQUAL_STRING("I2C", board_config::LCD_INTERFACE);
    TEST_ASSERT_EQUAL_INT8(26, board_config::SW1_PIN);
    TEST_ASSERT_EQUAL_INT8(27, board_config::SW2_PIN);

    // Pressure sensor clocked serial bus must remain isolated from LCD I2C pins.
    TEST_ASSERT_NOT_EQUAL(board_config::LCD_SDA_PIN, board_config::PRESSURE_CLK_PIN);
    TEST_ASSERT_NOT_EQUAL(board_config::LCD_SCL_PIN, board_config::PRESSURE_CLK_PIN);
    TEST_ASSERT_NOT_EQUAL(board_config::LCD_SDA_PIN, board_config::PRESSURE_DATA_PIN);
    TEST_ASSERT_NOT_EQUAL(board_config::LCD_SCL_PIN, board_config::PRESSURE_DATA_PIN);
}

// 2. Display initialization, availability & 1,024-byte framebuffer check
void test_mock_display_init_and_availability() {
    MockGraphicalDisplay lcd;
    TEST_ASSERT_FALSE(lcd.isAvailable());
    TEST_ASSERT_EQUAL_UINT32(1024U, static_cast<uint32_t>(lcd.getFrameBufferSize()));

    const DisplayInfo info = lcd.getInfo();
    TEST_ASSERT_EQUAL_UINT16(128U, info.widthPx);
    TEST_ASSERT_EQUAL_UINT16(64U, info.heightPx);
    TEST_ASSERT_EQUAL_UINT16(1024U, info.frameBufferBytes);
    TEST_ASSERT_EQUAL_STRING("ST7567", info.controller);
    TEST_ASSERT_EQUAL_UINT32(100000UL, info.i2cFrequencyHz);

    TEST_ASSERT_TRUE(lcd.init());
    TEST_ASSERT_TRUE(lcd.isAvailable());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::NONE),
                            static_cast<uint8_t>(lcd.getLastError()));

    // Verify failed init when disconnected
    MockGraphicalDisplay disconnectedLcd;
    disconnectedLcd.setConnected(false);
    disconnectedLcd.setInjectedError(DisplayError::I2C_NACK);
    TEST_ASSERT_FALSE(disconnectedLcd.init());
    TEST_ASSERT_FALSE(disconnectedLcd.isAvailable());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::I2C_NACK),
                            static_cast<uint8_t>(disconnectedLcd.getLastError()));
}

// 3. All drawing commands, widgets, contrast, sleep/wake & buffer update
void test_mock_display_drawing_commands_and_buffer_updates() {
    MockGraphicalDisplay lcd;
    TEST_ASSERT_TRUE(lcd.init());

    lcd.clear();
    lcd.setFont(DisplayFont::LARGE);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayFont::LARGE),
                            static_cast<uint8_t>(lcd.getCurrentFont()));

    lcd.drawText(2, 12, "TankView 2.0");
    lcd.drawLine(0, 14, 127, 14);
    lcd.drawRect(4, 18, 20, 10, false);
    lcd.drawCircle(64, 32, 6, true);

    const DisplayPoint triangle[3] = {{80, 20}, {90, 30}, {70, 30}};
    lcd.drawPolygon(triangle, 3U);

    const uint8_t dropletIcon[8] = {0x18, 0x3C, 0x7E, 0x7E, 0xFF, 0xFF, 0x7E, 0x3C};
    lcd.drawBitmapXbm(100, 18, 8, 8, dropletIcon);

    lcd.drawProgressBar(4, 34, 40, 8, 75U);
    lcd.drawWaterLevelIndicator(88, 16, 32, 44, 60U, true, 2U);

    TEST_ASSERT_TRUE(lcd.hasAnyPixelSet());
    TEST_ASSERT_TRUE(lcd.update());

    TEST_ASSERT_EQUAL_UINT32(1U, lcd.getClearCalls());
    TEST_ASSERT_EQUAL_UINT32(1U, lcd.getTextCalls());
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(1U, lcd.getLineCalls());
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(1U, lcd.getRectCalls());
    TEST_ASSERT_EQUAL_UINT32(1U, lcd.getCircleCalls());
    TEST_ASSERT_EQUAL_UINT32(1U, lcd.getPolygonCalls());
    TEST_ASSERT_EQUAL_UINT32(1U, lcd.getBitmapCalls());
    TEST_ASSERT_EQUAL_UINT32(1U, lcd.getProgressBarCalls());
    TEST_ASSERT_EQUAL_UINT32(1U, lcd.getWaterLevelCalls());
    TEST_ASSERT_EQUAL_UINT8(60U, lcd.getLastWaterLevelPct());
    TEST_ASSERT_TRUE(lcd.getLastWaterLevelSimulated());
    TEST_ASSERT_EQUAL_UINT32(1U, lcd.getSuccessfulUpdates());

    TEST_ASSERT_TRUE(lcd.setContrast(190U));
    TEST_ASSERT_EQUAL_UINT8(190U, lcd.getContrast());

    TEST_ASSERT_TRUE(lcd.setSleep(true));
    TEST_ASSERT_TRUE(lcd.isSleeping());
    TEST_ASSERT_TRUE(lcd.setSleep(false));
    TEST_ASSERT_FALSE(lcd.isSleeping());
}

// 4. Communication failure handling & recovery
void test_display_communication_failure_and_recovery() {
    MockGraphicalDisplay lcd;
    MockClock clock;
    HardwareCapabilityRegistry registry;
    registry.registerDefaults();

    TEST_ASSERT_TRUE(lcd.init());
    registry.setStatus(CapabilityId::GRAPHICAL_LCD_ST7567, CapabilityStatus::AVAILABLE);

    DisplayManager mgr(lcd, clock, &registry);
    TestStubScreen screen(ScreenId::HOME, "Home", true);
    TEST_ASSERT_TRUE(mgr.registerScreen(&screen));

    // Transient single timeout should fail the update but keep display available until threshold.
    lcd.setFailNextUpdate(true, DisplayError::I2C_TIMEOUT);
    TEST_ASSERT_FALSE(mgr.tick());
    TEST_ASSERT_TRUE(lcd.isAvailable());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::I2C_TIMEOUT),
                            static_cast<uint8_t>(lcd.getLastError()));
    TEST_ASSERT_EQUAL_UINT32(1U, mgr.getStats().failedUpdates);

    // Persistent disconnect crosses consecutive error threshold and marks LCD unavailable.
    lcd.setConnected(false);
    lcd.setInjectedError(DisplayError::I2C_NACK);
    for (uint8_t i = 0U; i < app_config::DISPLAY_MAX_CONSECUTIVE_ERRORS; ++i) {
        clock.advanceMs(app_config::DISPLAY_REFRESH_INTERVAL_MS);
        mgr.forceRefresh();
        TEST_ASSERT_FALSE(mgr.tick());
    }
    TEST_ASSERT_FALSE(lcd.isAvailable());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CapabilityStatus::FAILED),
                            static_cast<uint8_t>(registry.getStatus(CapabilityId::GRAPHICAL_LCD_ST7567)));

    // Reconnect display and advance past recovery interval -> non-blocking recovery succeeds.
    lcd.setConnected(true);
    clock.advanceMs(app_config::DISPLAY_RECOVERY_INTERVAL_MS);
    TEST_ASSERT_FALSE(mgr.tick());  // Recovery tick re-initializes LCD and schedules next render
    TEST_ASSERT_TRUE(lcd.isAvailable());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CapabilityStatus::AVAILABLE),
                            static_cast<uint8_t>(registry.getStatus(CapabilityId::GRAPHICAL_LCD_ST7567)));

    clock.advanceMs(app_config::DISPLAY_REFRESH_INTERVAL_MS);
    TEST_ASSERT_TRUE(mgr.tick());
    TEST_ASSERT_EQUAL_UINT32(1U, mgr.getStats().framesRendered);
}

// 5. Refresh scheduling (provisional <= 5 FPS) & unnecessary refresh avoidance
void test_display_manager_refresh_scheduling_and_dirty_skipping() {
    MockGraphicalDisplay lcd;
    MockClock clock;
    TEST_ASSERT_TRUE(lcd.init());

    DisplayManager mgr(lcd, clock);
    TEST_ASSERT_EQUAL_UINT32(200UL, mgr.getRefreshIntervalMs());  // 5 FPS default

    TestStubScreen staticScreen(ScreenId::SETTINGS, "Settings", true);
    TEST_ASSERT_TRUE(mgr.registerScreen(&staticScreen));

    // Initial render at t = 0
    TEST_ASSERT_TRUE(mgr.tick());
    TEST_ASSERT_EQUAL_UINT32(1U, mgr.getStats().framesRendered);
    TEST_ASSERT_EQUAL_UINT32(1U, lcd.getUpdateCalls());

    // Advance less than refresh interval (100 ms < 200 ms) -> rate-limited, no I2C write
    clock.advanceMs(100U);
    staticScreen.setDirty(true);
    TEST_ASSERT_FALSE(mgr.tick());
    TEST_ASSERT_EQUAL_UINT32(1U, lcd.getUpdateCalls());

    // Advance to 200 ms -> dirty screen renders
    clock.advanceMs(100U);
    TEST_ASSERT_TRUE(mgr.tick());
    TEST_ASSERT_EQUAL_UINT32(2U, mgr.getStats().framesRendered);

    // Advance another 200 ms with screen clean -> unnecessary refresh skipped!
    clock.advanceMs(200U);
    TEST_ASSERT_FALSE(mgr.tick());
    TEST_ASSERT_EQUAL_UINT32(2U, lcd.getUpdateCalls());
    TEST_ASSERT_EQUAL_UINT32(1U, mgr.getStats().framesSkipped);
}

// 6. Optional peripheral failure handling + Pump fail-safe OFF guarantee
void test_hardware_init_keeps_pump_off_when_display_fails() {
    MockRelay pumpRelay(true, true /* safetyLockedOff in Phase 2 */);
    MockI2cBus i2cBus;
    MockGpio gpio;
    MockClock clock;
    ButtonManager buttons(gpio, clock);
    MockGraphicalDisplay missingDisplay;
    missingDisplay.setConnected(false);  // Simulate missing/disconnected LCD

    HardwareCapabilityRegistry registry;
    HardwareInitManager initMgr(registry);

    HardwareInitDependencies deps{&pumpRelay, &i2cBus, &buttons, &missingDisplay, nullptr};
    const HardwareInitReport report = initMgr.initializeAll(deps);

    // Pump MUST be verified OFF and safety-locked OFF throughout Phase 2.
    TEST_ASSERT_TRUE(report.pumpSafeOffVerified);
    TEST_ASSERT_FALSE(pumpRelay.isEnergized());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(HalStatus::SAFETY_LOCKED),
                            static_cast<uint8_t>(pumpRelay.setEnergized(true)));
    TEST_ASSERT_FALSE(pumpRelay.isEnergized());

    // Optional display failure MUST NOT prevent core water management readiness.
    TEST_ASSERT_FALSE(report.displayReady);
    TEST_ASSERT_TRUE(report.i2cReady);
    TEST_ASSERT_TRUE(report.buttonsReady);
    TEST_ASSERT_TRUE(report.coreReady);
    TEST_ASSERT_EQUAL_UINT32(0U, static_cast<uint32_t>(report.criticalFailureCount));
    TEST_ASSERT_EQUAL_UINT32(1U, static_cast<uint32_t>(report.optionalFailureCount));

    // Verify I2C bus configured with confirmed pins & 100 kHz frequency.
    TEST_ASSERT_EQUAL_INT8(21, i2cBus.getSdaPin());
    TEST_ASSERT_EQUAL_INT8(22, i2cBus.getSclPin());
    TEST_ASSERT_EQUAL_UINT32(100000UL, i2cBus.getFrequencyHz());
    TEST_ASSERT_EQUAL_UINT16(board_config::I2C_TIMEOUT_MS, i2cBus.getTimeoutMs());
}

// 7. Phase 2 demonstration screen content & explicit SIMULATED indication
void test_phase2_demo_screen_renders_branding_and_simulated_flag() {
    MockGraphicalDisplay lcd;
    MockClock clock;
    TEST_ASSERT_TRUE(lcd.init());

    Phase2DemoScreen demo(68U, true);
    DisplayManager mgr(lcd, clock);
    TEST_ASSERT_TRUE(mgr.registerScreen(&demo));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ScreenId::DEMO_PHASE2),
                            static_cast<uint8_t>(mgr.getActiveScreenId()));

    TEST_ASSERT_TRUE(mgr.tick());
    TEST_ASSERT_TRUE(lcd.hasRenderedTextContaining(FW_PRODUCT_NAME));
    TEST_ASSERT_TRUE(lcd.hasRenderedTextContaining(FW_VERSION_STRING));
    TEST_ASSERT_TRUE(lcd.hasRenderedTextContaining("LCD: INIT OK"));
    TEST_ASSERT_TRUE(lcd.hasRenderedTextContaining("SIMULATED"));
    TEST_ASSERT_TRUE(lcd.hasRenderedTextContaining("PUMP: OFF"));
    TEST_ASSERT_EQUAL_UINT32(1U, lcd.getWaterLevelCalls());
    TEST_ASSERT_EQUAL_UINT8(68U, lcd.getLastWaterLevelPct());
    TEST_ASSERT_TRUE(lcd.getLastWaterLevelSimulated());
}

// 8. ButtonManager (SW1=GPIO26, SW2=GPIO27) & DisplayManager event consumption
void test_button_manager_events_and_display_navigation() {
    MockGpio gpio;
    MockClock clock;
    ButtonManager buttons(gpio, clock);

    const ButtonConfig cfg{board_config::SW1_PIN,
                           board_config::SW2_PIN,
                           true,
                           app_config::BUTTON_DEBOUNCE_MS,
                           app_config::BUTTON_LONG_PRESS_MS,
                           app_config::BUTTON_REPEAT_MS};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(HalStatus::OK),
                            static_cast<uint8_t>(buttons.init(cfg)));
    TEST_ASSERT_TRUE(gpio.isConfigured(26));
    TEST_ASSERT_TRUE(gpio.isConfigured(27));

    // Press SW1 (active-low -> LOW), bounce below debounce threshold must be ignored.
    gpio.setInputLevel(26, false);
    buttons.poll();
    clock.advanceMs(10U);
    buttons.poll();
    TEST_ASSERT_FALSE(buttons.hasEvents());

    // Hold past debounce -> PRESS generated
    clock.advanceMs(30U);
    buttons.poll();
    TEST_ASSERT_TRUE(buttons.isPressed(ButtonId::SW1));

    // Release after 120 ms -> RELEASE + SHORT_CLICK generated
    clock.advanceMs(120U);
    gpio.setInputLevel(26, true);
    buttons.poll();
    clock.advanceMs(40U);
    buttons.poll();

    ButtonEvent evt{};
    TEST_ASSERT_TRUE(buttons.popEvent(evt));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ButtonId::SW1), static_cast<uint8_t>(evt.id));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ButtonEventType::PRESS),
                            static_cast<uint8_t>(evt.type));

    TEST_ASSERT_TRUE(buttons.popEvent(evt));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ButtonEventType::RELEASE),
                            static_cast<uint8_t>(evt.type));

    TEST_ASSERT_TRUE(buttons.popEvent(evt));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ButtonEventType::SHORT_CLICK),
                            static_cast<uint8_t>(evt.type));

    // Verify DisplayManager consumes structured ButtonEvents and supports screen navigation.
    MockGraphicalDisplay lcd;
    TEST_ASSERT_TRUE(lcd.init());
    DisplayManager mgr(lcd, clock);

    TestStubScreen homeScreen(ScreenId::HOME, "Home");
    TestStubScreen pumpScreen(ScreenId::PUMP_STATUS, "Pump");
    homeScreen.setNextAction(DisplayNavAction::NEXT_SCREEN);

    TEST_ASSERT_TRUE(mgr.registerScreen(&homeScreen));
    TEST_ASSERT_TRUE(mgr.registerScreen(&pumpScreen));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ScreenId::HOME),
                            static_cast<uint8_t>(mgr.getActiveScreenId()));

    // Trigger SW2 short click and let DisplayManager consume it
    gpio.setInputLevel(27, false);
    buttons.poll();
    clock.advanceMs(40U);
    buttons.poll();
    gpio.setInputLevel(27, true);
    buttons.poll();
    clock.advanceMs(40U);
    buttons.poll();

    const size_t processed = mgr.processButtonEvents(buttons);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(1U, static_cast<uint32_t>(processed));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ScreenId::PUMP_STATUS),
                            static_cast<uint8_t>(mgr.getActiveScreenId()));
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_board_config_confirmed_lcd_and_buttons);
    RUN_TEST(test_mock_display_init_and_availability);
    RUN_TEST(test_mock_display_drawing_commands_and_buffer_updates);
    RUN_TEST(test_display_communication_failure_and_recovery);
    RUN_TEST(test_display_manager_refresh_scheduling_and_dirty_skipping);
    RUN_TEST(test_hardware_init_keeps_pump_off_when_display_fails);
    RUN_TEST(test_phase2_demo_screen_renders_branding_and_simulated_flag);
    RUN_TEST(test_button_manager_events_and_display_navigation);
    return UNITY_END();
}
