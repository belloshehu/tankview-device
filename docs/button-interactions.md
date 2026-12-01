# TankView 2.0 — Physical Button Interactions & Status Indicators

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 4 Provisional Application Bindings (Compile + Native Unity Verified — Ergonomics Subject to Bench Review)

---

## 1. Hardware Input & Indicator Assignments

Verified against `include/board_config.h`:

| Peripheral | GPIO | Interface | Driver |
|---|---:|---|---|
| `SW1` | `26` | Active-LOW digital input (`GPIO_INPUT_PULLUP`) | `ButtonManager` (`35 ms` debounce, `1000 ms` long press, `250 ms` repeat) |
| `SW2` | `27` | Active-LOW digital input (`GPIO_INPUT_PULLUP`) | `ButtonManager` |
| `RED_LED` | `33` | Digital output | `IndicatorController` (non-blocking) |
| `GREEN_LED` | `32` | Digital output | `IndicatorController` (non-blocking) |
| `BUZZER` | `13` | Digital output | `IndicatorController` (non-blocking) |

`ButtonManager` remains strictly a hardware-level debouncer/gesture recognizer in `lib/Board/`. All application-level navigation and control semantics live in `MenuManager` (`lib/MenuManager/`).

---

## 2. Provisional `SW1` / `SW2` Interaction Table

### 2.1 Global Priority Action (Active on ALL Screens)
| Gesture | Action | Notes |
|---|---|---|
| **`SW1 + SW2` simultaneous press (`CHORD_SW1_SW2`)** | **Priority Software Pump Stop** | Immediately submits `PumpCommand::makeStop()` (`PHYSICAL_BUTTON`) before any menu navigation, dismisses any open Confirmation dialog, and displays `SW STOP SENT`. |

> [!WARNING]
> **Software Stop Is NOT an Independent Hardware E-Stop**:
> `CHORD_SW1_SW2` is a convenient software priority stop handled by firmware. It CANNOT substitute for an independent, hardwired mechanical Emergency Stop pushbutton or series mechanical overflow float cutout wired directly in the pump contactor coil circuit.

### 2.2 Monitoring Screens (`HOME`, `PUMP_STATUS`, `DIAGNOSTICS`)
| Gesture | Action |
|---|---|
| `SW1` Short Click | Cycle monitoring views (`HOME -> PUMP_STATUS -> DIAGNOSTICS -> HOME`) |
| `SW1` Long Press (`>= 1000 ms`) | Open `MAIN_MENU` |
| `SW2` Short Click | Toggle between `HOME` and `PUMP_STATUS` |
| `SW2` Long Press (`>= 1000 ms`) | Return directly to `HOME` |

### 2.3 List Menu Screens (`MAIN_MENU`, `PUMP_CONTROL`, `OPERATING_MODE`, `SENSOR_SETTINGS`, `PRIMARY/SECONDARY_SENSOR_SELECT`, `FLOAT_CONFIG`, `PUMP_SETTINGS`)
| Gesture | Action |
|---|---|
| `SW1` Short Click | Advance highlight cursor to next menu item (wraps around) |
| `SW2` Short Click | Select highlighted item / trigger action (opens Confirmation dialog for hazardous or sensor-switching actions) |
| `SW2` Long Press (`>= 1000 ms`) | Navigate back one menu level (or to `HOME` from `MAIN_MENU`) |

### 2.4 Confirmation Dialog (`CONFIRMATION`)
*Used for Manual Pump Start, Primary/Secondary Sensor Change, Float Mode Change, and Factory Reset. Always opens with **`Cancel` highlighted** by default.*

| Gesture | Action |
|---|---|
| `SW1` Short Click | Toggle highlight between `Cancel` and `Confirm` |
| `SW2` Short Click | Execute highlighted choice (`Cancel` returns safely without changes; `Confirm` executes action) |
| `SW2` Long Press (`>= 1000 ms`) | Immediately cancel and return to previous screen |

---

## 3. Non-Blocking LED & Buzzer Patterns (`IndicatorController`)

`IndicatorController` (`lib/Board/IndicatorController.h`, `.cpp`) drives `RED_LED` (`GPIO33`), `GREEN_LED` (`GPIO32`), and `BUZZER` (`GPIO13`) purely from monotonic `IClock::millis()` timestamps — **zero `delay()` calls**.

### 3.1 Steady Base Patterns
| `IndicatorPattern` | Green LED (`GPIO32`) | Red LED (`GPIO33`) | Buzzer (`GPIO13`) |
|---|---|---|---|
| `NORMAL_OK` | Solid ON | OFF | OFF |
| `PUMP_START_ACCEPTED` (Running) | Fast pulse (`250 ms` toggle) | OFF | OFF |
| `COOLDOWN` | Slow blink (`1000 ms` toggle) | OFF | OFF |
| `SENSOR_FAILURE` | OFF | Medium blink (`500 ms` toggle) | OFF |
| `CRITICAL_FAULT` (`FAULT_LOCKOUT`) | OFF | Rapid blink (`200 ms` toggle) | Periodic `150 ms` chirp every `2000 ms` |

### 3.2 Transient Event Tone Overlays
| Event Pattern | Buzzer / LED Overlay |
|---|---|
| `PUMP_START_ACCEPTED`, `SENSOR_CONFIG_CHANGED`, `FAULT_RECOVERED` | Single crisp `120 ms` beep |
| `PUMP_STOPPED` | Short `80 ms` acknowledgement chirp |
| `START_REJECTED` | Double warning beep (`80 ms` ON, `80 ms` OFF, `80 ms` ON) + Red LED flash |
| `CRITICAL_FAULT`, `SENSOR_FAILURE` | Single `300 ms` warning tone + Red LED flash |
