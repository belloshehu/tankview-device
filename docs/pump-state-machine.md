# TankView 2.0 — Pump Control State Machine Specification

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 4 Implemented (Compile + Native Unity Verified — Physical Hardware Pending)

---

## 1. State Machine Overview

`PumpController` (`lib/PumpController/PumpController.h`, `PumpController.cpp`) implements a deterministic, single-threaded, rollover-safe finite state machine (`uint32_t` monotonic `IClock::millis()` arithmetic: `(nowMs - startMs) >= durationMs`).

Note: `PumpState::STATE_DISABLED` uses an explicit prefix to prevent C macro collision with Arduino-ESP32's `<esp32-hal-gpio.h>` `DISABLED` macro.

---

## 2. State Transition Diagram

```mermaid
stateDiagram-v2
    [*] --> INITIALIZING: Boot / Relay forced OFF
    INITIALIZING --> STATE_DISABLED: Config valid & Mode == OFF
    INITIALIZING --> IDLE: Config valid & Mode in {AUTO, MANUAL, SERVICE}
    INITIALIZING --> FAULT_LOCKOUT: Critical boot fault / E-stop active

    STATE_DISABLED --> IDLE: Mode changed from OFF (safe & no cooldown)
    STATE_DISABLED --> CONFIGURATION_PENDING: Safe config update begins
    STATE_DISABLED --> FAULT_LOCKOUT: Emergency stop / Critical fault

    IDLE --> STATE_DISABLED: Mode set to OFF
    IDLE --> START_PENDING: Confirmed Auto demand or valid Manual start cmd
    IDLE --> CONFIGURATION_PENDING: Safe config update begins
    IDLE --> FAULT_LOCKOUT: Emergency stop / Critical fault

    START_PENDING --> RUNNING: startConfirmMs elapsed & ISafetyAuthorizer OK & relay energized
    START_PENDING --> IDLE: Demand cleared / Safety denied / Stop cmd
    START_PENDING --> STATE_DISABLED: Mode set to OFF
    START_PENDING --> CONFIGURATION_PENDING: Safe config update begins
    START_PENDING --> FAULT_LOCKOUT: Emergency stop / Critical fault

    RUNNING --> STOPPING: Target reached / Float stop / Manual stop / Max runtime / Sensor fault / Mode change
    RUNNING --> FAULT_LOCKOUT: Emergency stop / Critical safety trip (relay immediately OFF)

    STOPPING --> COOLDOWN: Relay confirmed OFF & session finalized
    STOPPING --> FAULT_LOCKOUT: Emergency stop / Critical fault

    COOLDOWN --> IDLE: minRestartIntervalSec elapsed & Mode != OFF
    COOLDOWN --> STATE_DISABLED: Mode set to OFF
    COOLDOWN --> CONFIGURATION_PENDING: Safe config update begins
    COOLDOWN --> FAULT_LOCKOUT: Emergency stop / Critical fault

    CONFIGURATION_PENDING --> IDLE: Config committed & Mode != OFF
    CONFIGURATION_PENDING --> STATE_DISABLED: Config committed & Mode == OFF
    CONFIGURATION_PENDING --> FAULT_LOCKOUT: Emergency stop / Critical fault

    FAULT_LOCKOUT --> IDLE: Authorized RESET_FAULT & safe condition restored & Mode != OFF
    FAULT_LOCKOUT --> STATE_DISABLED: Authorized RESET_FAULT & Mode == OFF
```

---

## 3. Complete State Transition Table

| State | Relay Output | Entry Actions | Permitted Exits | Timeout / Fault / Invalid Handling |
|---|---|---|---|---|
| `INITIALIZING` | **Forced OFF** | `relay_.forceOff()`, initialize counters & timers | `STATE_DISABLED`, `IDLE`, `FAULT_LOCKOUT` | Rejects all start commands (`NOT_READY`) until `init()` completes cleanly. |
| `STATE_DISABLED` | **Forced OFF** | `relay_.forceOff()`, cancel pending start commands | `IDLE`, `CONFIGURATION_PENDING`, `FAULT_LOCKOUT` | Rejects start commands (`INVALID_MODE`). |
| `IDLE` | **OFF** | Clear active demand timer if sensor satisfied | `START_PENDING`, `STATE_DISABLED`, `CONFIGURATION_PENDING`, `FAULT_LOCKOUT` | Evaluates auto demand (if `AUTOMATIC`) or queued manual start (if `MANUAL`). Rejects start if daily runtime or hourly start cap exceeded. |
| `START_PENDING` | **OFF** | Record `pendingStartSinceMs`, track `pendingStartSource` & `pendingManualDurationSec` | `RUNNING`, `IDLE`, `STATE_DISABLED`, `CONFIGURATION_PENDING`, `FAULT_LOCKOUT` | Waits `startConfirmMs` (auto) or immediate safety vetting (manual). Re-checks `ISafetyAuthorizer::authorizeStart()` right before energizing; aborts cleanly to `IDLE` if demand vanishes or safety rejects. |
| `RUNNING` | **ON** (only if `ISafetyAuthorizer` & `IRelay` permit) | Open `PumpSessionRecord`, stamp `runStartedAtMs`, record start in 1-hour sliding window | `STOPPING`, `FAULT_LOCKOUT` | Continuously checks `ISafetyAuthorizer::authorizeContinueRunning()`, `maxContinuousRuntimeSec`, `maxManualRuntimeSec`, `dailyMaxRuntimeSec`, stop confirmation (`stopConfirmMs`), and sensor health/staleness/disagreement. Any stop condition immediately transitions to `STOPPING` (relay OFF). |
| `STOPPING` | **Forced OFF** | `relay_.forceOff()`, compute final monotonic duration, finalize & push `PumpSessionRecord` to `PumpSessionHistory`, emit `PUMP_STOPPED` event | `COOLDOWN`, `FAULT_LOCKOUT` | Deterministic immediate de-energization; transitions to `COOLDOWN` on relay OFF confirmation. |
| `COOLDOWN` | **Forced OFF** | Stamp `cooldownStartedAtMs`, enforce `minRestartIntervalSec` anti-short-cycle guard | `IDLE`, `STATE_DISABLED`, `CONFIGURATION_PENDING`, `FAULT_LOCKOUT` | Rejects all start commands with `RESTART_DELAY_ACTIVE` until `(nowMs - cooldownStartedAtMs) >= minRestartIntervalSec * 1000`. |
| `CONFIGURATION_PENDING` | **Forced OFF** | `relay_.forceOff()`, cancel pending starts, finalize any interrupted session with `SENSOR_CONFIGURATION_CHANGED` | `IDLE`, `STATE_DISABLED`, `FAULT_LOCKOUT` | Rejects all start commands with `CONFIGURATION_IN_PROGRESS` while `SensorConfigurationService` reinitializes sensors and persists NVS config. |
| `FAULT_LOCKOUT` | **Forced OFF** | `relay_.forceOff()`, finalize any active session (`faultEncountered = true`, `learningEligible = false`), latch lockout | `IDLE`, `STATE_DISABLED` | Ignores all start requests (`SAFETY_LOCKOUT`). Exits ONLY on authorized `RESET_FAULT` command after emergency stop / fault conditions are cleared. |

---

## 4. Emergency Shutdown Flow

`EMERGENCY_STOP` has **Priority Rank 1** in `PumpCommandQueue` (evicting lower-priority queued items if the queue is full) and can also be triggered directly via `PumpController::triggerEmergencyStop()`.

```mermaid
flowchart TD
    TRIG["Emergency Trigger\n(EMERGENCY_STOP cmd / Safety Trip)"] --> RELAY_OFF["Immediate relay_.forceOff()\n(GPIO25 -> LOW)"]
    RELAY_OFF --> CANCEL["Cancel all queued REQUEST_START commands"]
    CANCEL --> SESS{"Active pumping\nsession open?"}
    SESS -- "Yes" --> CLOSE["Finalize PumpSessionRecord:\nstopReason = EMERGENCY_STOP\nfaultEncountered = true\nlearningEligible = false"]
    SESS -- "No" --> LATCH
    CLOSE --> LATCH["Set safety_.triggerEmergencyStop()\nTransition -> FAULT_LOCKOUT\nEmit EMERGENCY_SHUTDOWN event"]
    LATCH --> RESET{"Authorized RESET_FAULT\nreceived?"}
    RESET -- "No / Unauthorized" --> STAY["Remain in FAULT_LOCKOUT\nRelay locked OFF"]
    RESET -- "Yes & Safe" --> CLR["Clear E-stop & lockout\nTransition -> IDLE or STATE_DISABLED"]
```

---

## 5. Structured Stop Reasons (All 18)

Defined in `PumpStopReason` ([PumpTypes.h](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/lib/PumpController/PumpTypes.h)):
`NONE`, `TARGET_LEVEL_REACHED`, `FLOAT_SWITCH_STOP`, `MANUAL_STOP`, `MODE_CHANGED`, `SENSOR_CONFIGURATION_CHANGED`, `EMERGENCY_STOP`, `MAXIMUM_RUNTIME_REACHED`, `SENSOR_FAILURE`, `SENSOR_STALE`, `SENSOR_DISAGREEMENT`, `SAFETY_INTERLOCK`, `SOURCE_WATER_UNAVAILABLE`, `DRY_RUN_DETECTED`, `ELECTRICAL_FAULT`, `POWER_INTERRUPTION`, `SYSTEM_RESET`, `CONFIGURATION_INVALID`, `UNKNOWN`.
