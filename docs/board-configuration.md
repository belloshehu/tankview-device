# TankView 2.0 — Board Configuration Reference

**Source of Truth**: [include/board_config.h](../include/board_config.h), [include/app_config.h](../include/app_config.h), [include/version.h](../include/version.h)

All hardware pin assignments reside exclusively in `include/board_config.h` and are validated at compile time via `static_assert`.

---

## 1. Confirmed GPIO & Bus Assignments (Phase 2 + Phase 3 Approved)

| Symbol | Value | Interface | Status |
|---|---|---|---|
| `REED_SENSOR_PIN` | `GPIO36` | ADC1_CH0 (input-only) | **CONFIRMED** (`3.3 kΩ` pull-up, `3.3 V` nominal) |
| `FLOAT_SWITCH_PIN` | `GPIO39` | Digital input-only | **CONFIRMED** (requires external pull resistor) |
| `PRESSURE_DATA_PIN` | `GPIO34` | Clocked serial DOUT (input-only) | **CONFIRMED** (`HX710B`, isolated from I2C) |
| `PRESSURE_CLK_PIN` | `GPIO23` | Clocked serial SCK (output) | **CONFIRMED** (`HX710B`, isolated from I2C) |
| `LCD_SDA_PIN` | `GPIO21` | Hardware I2C (`100 kHz`, `25 ms` timeout) | **CONFIRMED** (Surenoo ST7567 GLCD) |
| `LCD_SCL_PIN` | `GPIO22` | Hardware I2C (`100 kHz`, `25 ms` timeout) | **CONFIRMED** (Surenoo ST7567 GLCD) |
| `PUMP_RELAY_PIN` | `GPIO25` | Active-HIGH output | **CONFIRMED** (strictly locked OFF through Phase 3) |
| `BUZZER_PIN` | `GPIO13` | Digital output | **CONFIRMED** |
| `RED_LED_PIN` | `GPIO33` | Digital output | **CONFIRMED** |
| `GREEN_LED_PIN` | `GPIO32` | Digital output | **CONFIRMED** |
| `SW1_PIN` | `GPIO26` | Digital input (internal pull-up) | **CONFIRMED** |
| `SW2_PIN` | `GPIO27` | Digital input (internal pull-up) | **CONFIRMED** |

---

## 2. Unassigned Future Expansion / Safety Pins (`PIN_UNASSIGNED = -1`)

`OVERFLOW_SWITCH_PIN`, `CONTACTOR_FEEDBACK_PIN`, `SOURCE_LEVEL_PIN`, `LEAK_SENSOR_PIN`, `EMERGENCY_STOP_PIN`, `FLOW_INLET_PIN`, `FLOW_OUTLET_PIN`, `ULTRASONIC_TRIG_PIN`, `ULTRASONIC_ECHO_PIN`, `TEMP_ONEWIRE_PIN`, `RS485_TX_PIN`, `RS485_RX_PIN`, `RS485_DE_RE_PIN`, and optional I2C expansion addresses (`EXT_ADC`, `EXT_RTC`, `EXT_FRAM`, `GPIO_EXPANDER`) remain `PIN_UNASSIGNED` / `0x00` until corresponding hardware is added and approved.

---

## 3. Compile-Time Safety Assertions

`include/board_config.h` enforces at compile time:
1. No confirmed pin uses ESP32 internal SPI flash pins (`GPIO6–11`).
2. `REED_SENSOR_PIN` (`36`) resides strictly on Wi-Fi-safe **ADC1** (`GPIO32–39`).
3. Output pins (`PRESSURE_CLK_PIN`, `PUMP_RELAY_PIN`, `BUZZER_PIN`, `RED_LED_PIN`, `GREEN_LED_PIN`) never use ESP32 input-only pins (`GPIO34–39`).
4. `PRESSURE_CLK_PIN` (`23`) and `PRESSURE_DATA_PIN` (`34`) never share `LCD_SDA_PIN` (`21`) or `LCD_SCL_PIN` (`22`).
5. All 12 confirmed pins are mutually distinct, and LCD geometry is fixed to `128 × 64` (`1,024 B`).
