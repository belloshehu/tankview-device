# TankView 2.0 — Hardware Specification

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 14 Updated (Confirmed 4 MiB Flash / 0 B PSRAM + TankView V2 Pinout, HX710B & Surenoo ST7567 LCD)  
**Target MCU**: Espressif ESP32 (`esp32dev`, Dual-Core Xtensa LX6 @ 240 MHz — **Physical Flash: `4,194,304 B` (`4 MiB`), PSRAM: `0 B`**)

---

## 0. Physically Confirmed ESP32 Memory & Flash Constraints (Phase 14)

Measured directly on the target TankView ESP32 development board via Arduino diagnostic sketch:

| Hardware Parameter | Measured / Confirmed Value | Verification Basis & Engineering Implication |
|---|---:|---|
| **Physical Flash Capacity** | **`4,194,304 B` (`4 MiB`)** | Physically measured; divided across `app0` (`1,472 KiB`), `app1` (`1,472 KiB`), `webui` (`448 KiB`), `datafs` (`512 KiB`), `nvs` (`32 KiB`), `otadata` (`8 KiB`), `coredump` (`64 KiB`). |
| **PSRAM Capacity / Free PSRAM** | **`0 B` / `0 B`** | Physically measured; **mandatory zero-PSRAM constraint** for all current and future phases (no PSRAM-dependent libraries permitted). |
| **Diagnostic Sketch Free Heap** | `333,804 B` (~`326 KiB`) | Measured in minimal diagnostic sketch ONLY — **not** representative of available heap under full TankView Wi-Fi/TLS/HTTP/WS/Auth firmware load. |
| **Chip Architecture** | Standard Dual-Core ESP32 | Subject to runtime chip model/revision identification via `ESP.getChipModel()` / `ESP.getChipRevision()` on hardware bench. |
| **PCB & GPIO Compatibility** | Existing Fabricated TankView V2 PCB | Preserve board (`esp32dev`), GPIOs, and partition layout (`partitions/tankview_4mb.csv`) unless explicitly approved. |

---

## 1. Confirmed TankView V2 Hardware & GPIO Table

| Peripheral | Confirmed GPIO | Interface | Electrical / Hardware Notes |
|---|---:|---|---|
| **Resistive reed sensor** | `GPIO36` | `ADC1_CH0` (input-only) | Wi-Fi safe ADC1; voltage divider with provisional `3.3 kΩ` pull-up to `3.3 V`; calibrated via `analogReadMilliVolts()` |
| **Float switch** | `GPIO39` | Digital input (input-only) | **Requires external pull-up or pull-down resistor** (`GPIO34–39` lack internal pull resistors) |
| **Pressure sensor DOUT** | `GPIO34` | Dedicated clocked serial (input-only) | MPS20N0040D + **confirmed `HX710B`** 24-bit ADC; strictly isolated from I2C (`GPIO21`/`22`) |
| **Pressure sensor SCK** | `GPIO23` | Dedicated clocked serial (output) | `25` pulses = `10 Hz` diff (default), `27` pulses = `40 Hz` diff; SCK HIGH > `60 µs` enters power-down |
| **ST7567 GLCD SDA** | `GPIO21` | Hardware I2C (`100 kHz`) | Surenoo 2.2" `128 × 64` monochrome ST7567 blue-backlight LCD (NOT HD44780) |
| **ST7567 GLCD SCL** | `GPIO22` | Hardware I2C (`100 kHz`) | Bounded `25 ms` I2C timeout; `U8g2 @ 2.36.18` full `1,024 B` framebuffer |
| **Pump relay** | `GPIO25` | Active-HIGH digital output | External pull-down recommended for boot OFF; **strictly locked OFF through Phase 3** |
| **Buzzer** | `GPIO13` | Digital output | Drive via transistor/MOSFET stage (not directly from ESP32 pin) |
| **Red LED** | `GPIO33` | Digital output | Current-limiting series resistor required |
| **Green LED** | `GPIO32` | Digital output | Current-limiting series resistor required |
| **SW1** | `GPIO26` | Digital input (internal pull-up) | Structured `ButtonEvent` via `ButtonManager`; no permanent Phase 3 bindings |
| **SW2** | `GPIO27` | Digital input (internal pull-up) | Structured `ButtonEvent` via `ButtonManager`; no permanent Phase 3 bindings |

---

## 2. Confirmed Graphical LCD Specification

| Parameter | Confirmed Specification |
|---|---|
| **Manufacturer / Controller** | Surenoo / `ST7567` (NOT HD44780; do NOT use `LiquidCrystal_I2C`) |
| **Resolution / Size** | `128 × 64` px monochrome (`1,024 B` full framebuffer), `2.2"`, `56 × 44.6 mm`, blue backlight |
| **Bus & Clock** | Hardware I2C on `GPIO21`/`GPIO22` @ `100,000 Hz`, `25 ms` timeout, provisional `<= 5 FPS` |
| **Driver Library** | `olikraus/U8g2 @ 2.36.18` (`_F_HW_I2C`, configurable `LCD_I2C_ADDRESS` & `LCD_ST7567_PROFILE`) |

---

## 3. Unresolved Bench Hardware Verification Checklist

| ID | Verification Item | Technical Details & Action Required |
|---|---|---|
| **VER-LCD-01** | Physical 7-bit I2C Address | Verify via I2C scanner (`0x3F` provisional default vs. `0x3E`/`0x3D`/`0x3C`). |
| **VER-LCD-02** | LCD Supply Voltage & 3.3 V Logic | Confirm module VCC and idle SDA/SCL voltage <= `3.6 V` before connecting to ESP32. |
| **VER-LCD-03** | ST7567 Init Profile, Contrast & Orientation | Test `LCD_ST7567_PROFILE` (`0..3`), `LCD_DEFAULT_CONTRAST`, and `LCD_ROTATION_DEG` on bench. |
| **VER-LCD-04** | I2C Pull-Ups & Transfer Duration | Confirm `4.7 kΩ` 3.3 V pull-ups and measure `lastTransferDurationUs` at `100 kHz`. |
| **VER-SEN-01** | MPS20N0040D Range & Trapped-Air Calibration | Confirm actual pressure span (`0–40 kPa` provisional), two-point raw calibration, pneumatic leak tightness, condensation trap, and keep sensor dry. |
| **VER-SEN-02** | Resistive Reed Ladder Characterization | Measure physical pull-up (`3.3 kΩ` nominal), supply voltage (`3.3 V`), exact step resistances, ordering (increasing vs. decreasing), and ADC1 calibrated voltages on `GPIO36`. |
| **VER-SEN-03** | Float Switch External Pull & Polarity | Verify external pull-up/pull-down on `GPIO39`, NO/NC contact type, and installed tank threshold %. |
| **VER-SAF-01** | Independent Hardware Interlocks | Confirm series mechanical overflow cutout, dry-run protection, contactor feedback, and AC isolation (see [safety-specification.md](safety-specification.md)). |
