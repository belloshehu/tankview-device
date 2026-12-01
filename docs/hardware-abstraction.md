# TankView 2.0 — Hardware Abstraction Layer (HAL) Design

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 2 Implemented & Host-Tested (Compile + Native Unity Verified)

---

## 1. Layered HAL Architecture

To keep TankView 2.0 deterministic, safety-isolated, and unit-testable on the host (`[env:native]`), hardware access is split into two unidirectional libraries:

```text
include/
  board_config.h   -> Single source of truth for GPIO, I2C, display profile & compile-time asserts
  app_config.h     -> Timing, refresh rate, debounce, queue depth & registry capacity constants
  version.h        -> Product identity & semantic firmware version

lib/Board/         -> Core hardware interfaces, ESP32 HAL, Mock HAL, ButtonManager,
                      HardwareCapabilityRegistry, HardwareInitManager
  (no dependency on lib/Display/)

lib/Display/       -> IGraphicalDisplay, St7567U8g2Display (U8g2), MockGraphicalDisplay,
                      IDisplayScreen, DisplayManager, Phase2DemoScreen
  (depends one-way on lib/Board/ only; strictly decoupled from PumpController & SensorManager)
```

---

## 2. Core HAL Contracts (`lib/Board/`)

| Component | Purpose | ESP32 Implementation | Mock Implementation |
|---|---|---|---|
| `IClock` | Monotonic `millis()` / `micros()` timebase | `Esp32Clock` | `MockClock` |
| `IGpio` | Safe pin direction & digital read/write (rejects flash pins 6–11) | `Esp32Gpio` | `MockGpio` |
| `IRelay` | Fail-safe relay driver (`initSafeOff()`, `forceOff()`, optional `safetyLockedOff`) | `Esp32Relay` (pre-writes OFF before `OUTPUT` mode) | `MockRelay` |
| `II2cBus` | Bounded-timeout hardware I2C (`init`, `probe`, `recoverBus`) | `Esp32I2cBus` (`Wire`, 100 kHz, 25 ms timeout, 9-clock recovery) | `MockI2cBus` |
| `IAdc`, `IPulseCounter`, `IWatchdog` | Interfaces for analog, flow PCNT, and TWDT | `Esp32Watchdog` (Phase 2); ADC/PCNT drivers in Phase 3 | `MockWatchdog` |
| `IOptionalPeripheral` | Common lifecycle contract (`init`, `isAvailable`, `getName`) for non-critical peripherals | Implemented by `IGraphicalDisplay` | Implemented by `MockGraphicalDisplay` |

### `ButtonManager` (`lib/Board/ButtonManager.h/.cpp`)
- Samples `SW1` (`GPIO26`) and `SW2` (`GPIO27`) through `IGpio` and `IClock`.
- Applies `35 ms` debouncing and generates structured `ButtonEvent` records (`PRESS`, `RELEASE`, `SHORT_CLICK`, `LONG_PRESS`, `REPEAT`, `CHORD_PRESS`) in a fixed-size 16-entry ring buffer (zero dynamic heap allocation).
- **Phase 2 Policy**: Button functions are **not permanently assigned**; `DisplayManager` consumes structured events and forwards them to the active `IDisplayScreen`.

### `HardwareCapabilityRegistry` & `HardwareInitManager`
- `HardwareCapabilityRegistry` tracks up to 24 hardware capabilities in static memory (`PUMP_RELAY`, `I2C_LCD_BUS`, `GRAPHICAL_LCD_ST7567`, `BUTTON_SW1`, `BUTTON_SW2`, `PRESSURE_SENSOR_BUS`, plus all auxiliary/expansion peripherals), distinguishing `critical` vs. `optional` subsystems.
- `HardwareInitManager::initializeAll()` enforces strict deterministic boot ordering:
  1. **Pump Relay First**: Executes `initSafeOff()` + `forceOff()` and verifies `!isEnergized()` before touching any peripheral bus.
  2. **LCD I2C Bus**: Initializes `GPIO21`/`GPIO22` at `100 kHz` with `25 ms` timeout.
  3. **Physical Buttons**: Initializes `SW1`/`SW2` in `ButtonManager`.
  4. **Optional Graphical LCD**: Attempts `display->init()`. If the display is absent or NAKs I2C, `GRAPHICAL_LCD_ST7567` is marked `FAILED` while `coreReady` remains `true`—guaranteeing display faults never disable water management.

---

## 3. Graphical Display Abstraction (`lib/Display/`)

### `IGraphicalDisplay`
Provides a reusable, controller-independent monochrome graphics API:
- Lifecycle & status: `init()`, `isAvailable()`, `getInfo()`
- Framebuffer primitives: `clear()`, `setFont()`, `setDrawColor()`, `drawText()`, `drawLine()`, `drawRect()`, `drawCircle()`, `drawPolygon()`, `drawBitmapXbm()`
- Reusable widgets: `drawProgressBar()`, `drawWaterLevelIndicator()` (renders tank outline, graduation ticks, surface wave, and distinct hatched fill when `isSimulated == true`)
- Hardware control: `update()`, `setContrast()`, `setSleep()`, `isSleeping()`
- Error diagnostics: `getLastError()`, `getConsecutiveErrorCount()`, `getTotalErrorCount()`, `getLastTransferDurationUs()`, `resetErrors()`

### `St7567U8g2Display` (Arduino / ESP32 Driver)
- Uses `olikraus/U8g2 @ 2.36.18` in **full-frame-buffer mode** (`1,024 bytes` static buffer for `128 × 64` monochrome pixels).
- Supports compile-time selection among U8g2's four 128×64 ST7567 HW I2C profiles (`ENH_DG128064I`, `ENH_DG128064`, `JLX12864`, `OS12864`) via `LCD_ST7567_PROFILE`, rotation via `LCD_ROTATION_DEG`, and 7-bit I2C address via `LCD_I2C_ADDRESS`.
- Explicitly calls `u8g2.setI2CAddress(addr7Bit << 1)` and `u8g2.setBusClock(100000)` before `u8g2.begin()` (overriding U8g2's default `0x3C` address and `400 kHz` ST7567 clock).
- Performs bounded `II2cBus::probe()` checks around initialization and `update()` transfers so missing/disconnected hardware produces deterministic `DisplayError::I2C_NACK` / `I2C_TIMEOUT` errors and transitions `isAvailable()` to `false` after `3` consecutive errors.

### `DisplayManager` & Prepared Future Screen Architecture
- Holds up to `8` statically registered `IDisplayScreen*` screens (`zero dynamic allocation`).
- Enforces provisional refresh pacing (`200 ms` default = `5 FPS` max) and skips redundant I2C flushes whenever `!forceRefresh_ && !active->needsRedraw(nowMs)`.
- Handles unavailable displays without blocking: skips rendering and performs a single non-blocking `init()` recovery probe every `5,000 ms`, syncing recovered status back to `HardwareCapabilityRegistry`.
- Ready for future application screens via `ScreenId`:
  - `ScreenId::DEMO_PHASE2` *(implemented in Phase 2: `Phase2DemoScreen`)*
  - `ScreenId::HOME` *(Phase 12/14)*
  - `ScreenId::PUMP_STATUS` *(Phase 4/14)*
  - `ScreenId::SENSOR_DIAGNOSTICS` *(Phase 3/14)*
  - `ScreenId::PREDICTIVE_MODE` *(Phase 7/14)*
  - `ScreenId::CONNECTIVITY` *(Phase 8/14)*
  - `ScreenId::SETTINGS` *(Phase 13/14)*
  - `ScreenId::FAULT` *(Phase 5/14)*

---

## 4. Mock HAL & Automated Verification

`MockBoardHal.h` and `MockGraphicalDisplay.h` allow full host-side Unity testing (`pio test -e native`) without physical hardware:
- `MockGraphicalDisplay` maintains a `1,024`-byte simulated framebuffer, counts every drawing primitive/widget call, captures rendered strings without heap allocation, and supports injecting init failures, I2C NACKs, I2C timeouts, and disconnect/reconnect recovery cycles.
- Verified in [test_phase2_hal.cpp](../test/test_phase2_hal/test_phase2_hal.cpp) (`8 / 8` tests passing on `[env:native]`).
