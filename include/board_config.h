#ifndef TANKVIEW_BOARD_CONFIG_H
#define TANKVIEW_BOARD_CONFIG_H

#include <stdint.h>

namespace tankview {
namespace board_config {

// Sentinel for unfinalized GPIO pins awaiting schematic review & approval.
constexpr int8_t PIN_UNASSIGNED = -1;

// Helper for compile-time ESP32 pin constraints.
constexpr bool isEsp32FlashPin(int8_t pin) {
    return (pin >= 6 && pin <= 11);
}

constexpr bool isEsp32Adc1Pin(int8_t pin) {
    return (pin >= 32 && pin <= 39);
}

constexpr bool isEsp32InputOnlyPin(int8_t pin) {
    return (pin >= 34 && pin <= 39);
}

// ============================================================================
// 1. CONFIRMED GRAPHICAL LCD HARDWARE SPECIFICATION (Phase 2)
//    Manufacturer : Surenoo
//    Resolution   : 128 x 64 monochrome graphical LCD (2.2", 56 x 44.6 mm)
//    Controller   : ST7567 (NOT HD44780 — do NOT use LiquidCrystal_I2C)
//    Backlight    : Blue
//    Interface    : Hardware I2C (dedicated LCD I2C bus)
// ============================================================================
constexpr int8_t   LCD_SDA_PIN          = 21;        // CONFIRMED
constexpr int8_t   LCD_SCL_PIN          = 22;        // CONFIRMED
constexpr int8_t   LCD_RST_PIN          = PIN_UNASSIGNED;  // Not wired (soft reset via ST7567 0xE2)
constexpr uint32_t I2C_FREQUENCY        = 100000UL;  // CONFIRMED: 100 kHz standard mode
constexpr uint16_t I2C_TIMEOUT_MS       = 25U;       // Bounded I2C transfer timeout (ms)

constexpr uint16_t LCD_WIDTH_PX         = 128U;
constexpr uint16_t LCD_HEIGHT_PX        = 64U;
constexpr uint16_t LCD_FRAMEBUFFER_SIZE = (LCD_WIDTH_PX * LCD_HEIGHT_PX) / 8U;  // 1024 bytes

constexpr const char* LCD_MANUFACTURER  = "Surenoo";
constexpr const char* LCD_CONTROLLER    = "ST7567";
constexpr const char* LCD_INTERFACE     = "I2C";

// Configurable 7-bit I2C address — MUST BE VERIFIED ON PHYSICAL SURENOO MODULE.
// Common ST7567 I2C 7-bit addresses: 0x3F (8-bit 0x7E), 0x3E (0x7C), 0x3D (0x7A), 0x3C (0x78).
#ifndef LCD_I2C_ADDRESS
#define LCD_I2C_ADDRESS 0x3F
#endif
constexpr uint8_t LCD_I2C_ADDR_7BIT = static_cast<uint8_t>(LCD_I2C_ADDRESS);

// Selectable ST7567 U8g2 initialization profile.
enum class St7567InitProfile : uint8_t {
    ENH_DG128064I = 0,
    ENH_DG128064  = 1,
    JLX12864      = 2,
    OS12864       = 3
};

#ifndef LCD_ST7567_PROFILE
#define LCD_ST7567_PROFILE 0
#endif
constexpr St7567InitProfile LCD_INIT_PROFILE =
    static_cast<St7567InitProfile>(LCD_ST7567_PROFILE);

#ifndef LCD_ROTATION_DEG
#define LCD_ROTATION_DEG 0
#endif
constexpr uint16_t LCD_ROTATION = static_cast<uint16_t>(LCD_ROTATION_DEG);

#ifndef LCD_ST7567_REG_RATIO
#define LCD_ST7567_REG_RATIO 3
#endif
constexpr uint8_t LCD_REG_RATIO_DEFAULT = static_cast<uint8_t>(LCD_ST7567_REG_RATIO);

#ifndef LCD_DEFAULT_CONTRAST
#define LCD_DEFAULT_CONTRAST 104
#endif
constexpr uint8_t LCD_CONTRAST_DEFAULT = static_cast<uint8_t>(LCD_DEFAULT_CONTRAST);

// ============================================================================
// 2. CONFIRMED PHYSICAL BUTTONS (Phase 2)
// ============================================================================
constexpr int8_t SW1_PIN             = 26;    // CONFIRMED: GPIO26
constexpr int8_t SW2_PIN             = 27;    // CONFIRMED: GPIO27
constexpr bool   BUTTON_ACTIVE_LOW   = true;  // Internal pull-up; pressed == LOW

// ============================================================================
// 3. CONFIRMED TANKVIEW V2 WATER-LEVEL SENSORS (Approved Phase 3)
// ============================================================================
// Resistive reed switch ladder on ADC1_CH0 (GPIO36, input-only) with 3.3 kOhm pull-up to 3.3 V
constexpr int8_t   REED_SENSOR_PIN        = 36;      // CONFIRMED: GPIO36 (ADC1_CH0)
constexpr float    REED_VCC_MV_DEFAULT    = 3300.0f; // Configurable supply voltage (mV)
constexpr float    REED_PULLUP_OHMS       = 3300.0f; // Configurable pull-up resistor (Ohms)

// Binary float switch on GPIO39 (input-only — REQUIRES external pull-up or pull-down on PCB!)
constexpr int8_t   FLOAT_SWITCH_PIN       = 39;      // CONFIRMED: GPIO39 (input-only)

// Dedicated HX710B clocked serial interface for MPS20N0040D pressure sensor.
// CRITICAL CONSTRAINT: Must NEVER share LCD_SDA_PIN (21) or LCD_SCL_PIN (22).
constexpr int8_t   PRESSURE_DATA_PIN      = 34;      // CONFIRMED: GPIO34 (DOUT, input-only)
constexpr int8_t   PRESSURE_CLK_PIN       = 23;      // CONFIRMED: GPIO23 (SCK, output)
constexpr const char* PRESSURE_ADC_MODEL  = "HX710B";
constexpr float    PRESSURE_DEFAULT_MIN_PA = 0.0f;
constexpr float    PRESSURE_DEFAULT_MAX_PA = 40000.0f;  // Provisional MPS20N0040D 0-40 kPa

// ============================================================================
// 4. CONFIRMED PUMP CONTROL & LOCAL INDICATORS (Approved Phase 3)
//    Pump relay MUST default to OFF and remain safety-locked OFF throughout Phase 3.
// ============================================================================
constexpr int8_t PUMP_RELAY_PIN          = 25;    // CONFIRMED: Active-HIGH w/ external pull-down
constexpr bool   PUMP_RELAY_ACTIVE_HIGH  = true;
constexpr int8_t BUZZER_PIN              = 13;    // CONFIRMED: Digital output
constexpr int8_t RED_LED_PIN             = 33;    // CONFIRMED: Digital output
constexpr int8_t GREEN_LED_PIN           = 32;    // CONFIRMED: Digital output
constexpr int8_t STATUS_LED_PIN          = GREEN_LED_PIN;  // Backwards-compatible alias

// ============================================================================
// 5. UNASSIGNED AUXILIARY / FUTURE INTERLOCK & EXPANSION PINS (Pending Hardware)
//    Note: Software-monitored FLOAT_SWITCH_PIN (GPIO39) is NOT independent HW overflow protection.
// ============================================================================
constexpr int8_t OVERFLOW_SWITCH_PIN     = PIN_UNASSIGNED;  // Future independent HW overflow sense
constexpr int8_t CONTACTOR_FEEDBACK_PIN  = PIN_UNASSIGNED;  // Future isolated contactor aux contact
constexpr int8_t SOURCE_LEVEL_PIN        = PIN_UNASSIGNED;  // Future borehole / sump source sense
constexpr int8_t LEAK_SENSOR_PIN         = PIN_UNASSIGNED;  // Future water leakage input
constexpr int8_t EMERGENCY_STOP_PIN      = PIN_UNASSIGNED;  // Future E-stop input
constexpr int8_t FLOW_INLET_PIN          = PIN_UNASSIGNED;  // Future PCNT pulse input
constexpr int8_t FLOW_OUTLET_PIN         = PIN_UNASSIGNED;  // Future PCNT pulse input
constexpr int8_t ULTRASONIC_TRIG_PIN     = PIN_UNASSIGNED;
constexpr int8_t ULTRASONIC_ECHO_PIN     = PIN_UNASSIGNED;
constexpr int8_t TEMP_ONEWIRE_PIN        = PIN_UNASSIGNED;
constexpr int8_t RS485_TX_PIN            = PIN_UNASSIGNED;
constexpr int8_t RS485_RX_PIN            = PIN_UNASSIGNED;
constexpr int8_t RS485_DE_RE_PIN         = PIN_UNASSIGNED;

// Optional I2C expansion device addresses (0x00 = not populated / unverified)
constexpr uint8_t EXT_ADC_I2C_ADDR       = 0x00;
constexpr uint8_t EXT_RTC_I2C_ADDR       = 0x00;
constexpr uint8_t EXT_FRAM_I2C_ADDR      = 0x00;
constexpr uint8_t GPIO_EXPANDER_I2C_ADDR = 0x00;

// ============================================================================
// 6. COMPILE-TIME PIN SAFETY & BUS ISOLATION INVARIANTS
// ============================================================================
static_assert(!isEsp32FlashPin(LCD_SDA_PIN), "LCD_SDA_PIN must not use ESP32 flash pins 6-11");
static_assert(!isEsp32FlashPin(LCD_SCL_PIN), "LCD_SCL_PIN must not use ESP32 flash pins 6-11");
static_assert(!isEsp32FlashPin(SW1_PIN), "SW1_PIN must not use ESP32 flash pins 6-11");
static_assert(!isEsp32FlashPin(SW2_PIN), "SW2_PIN must not use ESP32 flash pins 6-11");
static_assert(!isEsp32FlashPin(REED_SENSOR_PIN), "REED_SENSOR_PIN must not use flash pins");
static_assert(!isEsp32FlashPin(FLOAT_SWITCH_PIN), "FLOAT_SWITCH_PIN must not use flash pins");
static_assert(!isEsp32FlashPin(PRESSURE_DATA_PIN), "PRESSURE_DATA_PIN must not use flash pins");
static_assert(!isEsp32FlashPin(PRESSURE_CLK_PIN), "PRESSURE_CLK_PIN must not use flash pins");
static_assert(!isEsp32FlashPin(PUMP_RELAY_PIN), "PUMP_RELAY_PIN must not use flash pins");
static_assert(!isEsp32FlashPin(BUZZER_PIN), "BUZZER_PIN must not use flash pins");
static_assert(!isEsp32FlashPin(RED_LED_PIN), "RED_LED_PIN must not use flash pins");
static_assert(!isEsp32FlashPin(GREEN_LED_PIN), "GREEN_LED_PIN must not use flash pins");

// Wi-Fi safety: resistive reed analog input MUST reside on ADC1 (GPIO32-39).
static_assert(isEsp32Adc1Pin(REED_SENSOR_PIN), "REED_SENSOR_PIN must use Wi-Fi-safe ADC1");

// Output pins must never be assigned to ESP32 input-only GPIOs (34-39).
static_assert(!isEsp32InputOnlyPin(PRESSURE_CLK_PIN), "PRESSURE_CLK_PIN must support output");
static_assert(!isEsp32InputOnlyPin(PUMP_RELAY_PIN), "PUMP_RELAY_PIN must support output");
static_assert(!isEsp32InputOnlyPin(BUZZER_PIN), "BUZZER_PIN must support output");
static_assert(!isEsp32InputOnlyPin(RED_LED_PIN), "RED_LED_PIN must support output");
static_assert(!isEsp32InputOnlyPin(GREEN_LED_PIN), "GREEN_LED_PIN must support output");

// Bus isolation: HX710B pressure sensor clocked serial MUST NEVER share LCD I2C lines.
static_assert(PRESSURE_CLK_PIN != LCD_SDA_PIN && PRESSURE_CLK_PIN != LCD_SCL_PIN,
              "Pressure sensor SCK must NOT share LCD I2C pins");
static_assert(PRESSURE_DATA_PIN != LCD_SDA_PIN && PRESSURE_DATA_PIN != LCD_SCL_PIN,
              "Pressure sensor DOUT must NOT share LCD I2C pins");
static_assert(PRESSURE_CLK_PIN != PRESSURE_DATA_PIN,
              "Pressure sensor SCK and DOUT must be distinct pins");

// Distinctness of confirmed GPIOs
static_assert(LCD_SDA_PIN != LCD_SCL_PIN, "LCD SDA and SCL must be distinct");
static_assert(SW1_PIN != SW2_PIN, "SW1 and SW2 must be distinct");
static_assert(SW1_PIN != LCD_SDA_PIN && SW1_PIN != LCD_SCL_PIN, "SW1 conflicts with LCD I2C");
static_assert(SW2_PIN != LCD_SDA_PIN && SW2_PIN != LCD_SCL_PIN, "SW2 conflicts with LCD I2C");
static_assert(REED_SENSOR_PIN != FLOAT_SWITCH_PIN && REED_SENSOR_PIN != PRESSURE_DATA_PIN,
              "Sensor input pins must be distinct");
static_assert(FLOAT_SWITCH_PIN != PRESSURE_DATA_PIN, "Float switch and pressure DOUT must differ");
static_assert(PUMP_RELAY_PIN != LCD_SDA_PIN && PUMP_RELAY_PIN != LCD_SCL_PIN &&
                  PUMP_RELAY_PIN != SW1_PIN && PUMP_RELAY_PIN != SW2_PIN &&
                  PUMP_RELAY_PIN != PRESSURE_CLK_PIN && PUMP_RELAY_PIN != BUZZER_PIN &&
                  PUMP_RELAY_PIN != RED_LED_PIN && PUMP_RELAY_PIN != GREEN_LED_PIN,
              "PUMP_RELAY_PIN conflicts with another assigned output/interface");
static_assert(RED_LED_PIN != GREEN_LED_PIN && RED_LED_PIN != BUZZER_PIN &&
                  GREEN_LED_PIN != BUZZER_PIN,
              "LED and buzzer pins must be distinct");

static_assert(LCD_WIDTH_PX == 128U && LCD_HEIGHT_PX == 64U,
              "Surenoo ST7567 resolution must be 128x64");
static_assert(LCD_FRAMEBUFFER_SIZE == 1024U,
              "128x64 monochrome full frame buffer must be 1024 bytes");

}  // namespace board_config
}  // namespace tankview

#endif  // TANKVIEW_BOARD_CONFIG_H
