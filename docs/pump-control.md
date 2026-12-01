# TankView 2.0 — Pump Control Architecture & Sensor Strategies

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 4 Implemented (Compile + Native Unity Verified — Physical Hardware Pending)

---

## 1. Purpose & Control Authority

`PumpController` (`lib/PumpController/`) is the **sole software authority** permitted to command the pump relay (`PUMP_RELAY_PIN = GPIO25`, active-HIGH). Neither sensor drivers, `SensorManager`, `MenuManager`, `ButtonManager`, nor future Web/BLE/Mobile/Cloud modules may directly actuate the relay.

Every relay energization request MUST pass through:
1. **Command Validation & Priority Arbitration** (`PumpCommandQueue`)
2. **Deterministic State Machine Guards** (`PumpState` & `PumpMode`)
3. **Sensor Health, Freshness & Calibration Verification** (`SensorManager`)
4. **Foundational Safety Authorization** (`ISafetyAuthorizer` — Phase 4 `ProductionSafetyAuthorizer` strictly prohibits physical relay activation until Phase 5 `SafetyManager` and hardware safety verification are complete)

---

## 2. Operating Modes vs. Pump States

Operating mode (`PumpMode`) represents **user/system intent** and is strictly separated from physical/operational execution state (`PumpState`).

| `PumpMode` | Allowed Automatic Start | Allowed Manual Start | Phase 4 Behavior |
|---|---|---|---|
| `OFF` | Never | Never | Pump forced off; transitions active states to `STATE_DISABLED`. |
| `AUTOMATIC` | Yes (when sensor strategy & safety authorize) | Rejected (`INVALID_MODE`) | Drives automatic fill cycles according to the active sensor's measurement semantics. |
| `MANUAL` | Never | Yes (requires explicit bounded `requestedDurationSec <= maxManualRuntimeSec` + deliberate confirmation) | Runs until manual duration expires, stop command received, safety/overflow condition trips, or hard runtime limit triggers. |
| `PREDICTIVE` | Not ready | Not ready | Explicitly defined for Phase 7; returns `PumpCommandResultCode::NOT_READY` and never starts the pump in Phase 4. |
| `SERVICE` | Never | Restricted diagnostics only | Reserved for controlled maintenance; physical relay stays locked OFF until Phase 5 & bench verification. |

---

## 3. Sensor-Specific Automatic Control Strategies

`PumpController` adapts its automatic control evaluation to the active sensor's physical measurement category rather than forcing binary switches into fabricated percentages.

### 3.1 Float Switch Strategy (Factory Default — `FLOAT_SWITCH`)

The factory-default primary sensor is the mechanical float switch on `GPIO39` (`FloatControlMode::CABLE_HYSTERESIS`). `PumpController` supports four explicit float operating modes (`FloatControlMode`):

| `FloatControlMode` | Automatic Start Condition | Automatic Stop Condition |
|---|---|---|
| `CABLE_HYSTERESIS` (Default) | Debounced, healthy, fresh float reports **LOW / Fill Demand** for `startConfirmMs` | Debounced, healthy, fresh float reports **FULL / No Demand** for `stopConfirmMs` (uses physical tether hysteresis; no percentage thresholds invented) |
| `FIXED_HIGH_LEVEL` | Automatic start **disallowed** (sensor only proves tank is not at high limit; cannot detect low level) | Immediately stops pumping when high-level float activates (also protects manual runs) |
| `FIXED_LOW_LEVEL` | Automatic start **disallowed** without a secondary high-level stop sensor (prevents unguarded overflow) | Stops immediately if faulted/stale or secondary stop triggers |
| `SUPPLEMENTARY` | Automatic start **disallowed** as sole primary sensor | Acts as an auxiliary threshold cross-check alongside a continuous/discrete primary sensor |

```mermaid
flowchart TD
    TICK["PumpController::tick() in AUTOMATIC mode"] --> CHK_HLTH{"Float sensor HEALTHY,\ncalibrated & fresh?"}
    CHK_HLTH -- "No (FAULT/STALE/UNVERIFIED)" --> STOP_FLT["Force Pump OFF\n(SENSOR_FAILURE / SENSOR_STALE)"]
    CHK_HLTH -- "Yes" --> MODE{"FloatControlMode?"}
    MODE -- "CABLE_HYSTERESIS" --> STATE{"Debounced float state?"}
    MODE -- "FIXED_HIGH_LEVEL" --> HIGH_CHK{"High limit reached?"}
    HIGH_CHK -- "Yes" --> STOP_H["Stop Pump\n(FLOAT_SWITCH_STOP)"]
    HIGH_CHK -- "No" --> NO_AUTO["Do NOT auto-start\n(High-only sensor)"]
    MODE -- "FIXED_LOW_LEVEL / SUPPLEMENTARY" --> NO_AUTO2["Do NOT auto-start\n(Insufficient stop protection)"]

    STATE -- "LOW / Fill Demand" --> RUN_CHK{"Currently IDLE?"}
    RUN_CHK -- "Yes" --> START_PEND["Enter START_PENDING\nWait startConfirmMs + Safety OK"]
    START_PEND --> AUTH{"ISafetyAuthorizer\npermits start?"}
    AUTH -- "Yes" --> RUN["Enter RUNNING\n(Monitor maxContinuousRuntimeSec)"]
    AUTH -- "No" --> ABORT["Abort to IDLE / LOCKOUT\nRecord rejection reason"]
    STATE -- "FULL / Satisfied" --> IS_RUN{"Currently RUNNING?"}
    IS_RUN -- "Yes" --> STOP_CONF["Confirm stopConfirmMs\n-> STOPPING -> COOLDOWN\n(FLOAT_SWITCH_STOP)"]
    IS_RUN -- "No" --> IDLE["Remain IDLE"]
```

### 3.2 Resistive Reed Ladder Strategy (`RESISTIVE_REED`)
- Uses conservative **interval-bound evaluation** rather than assuming continuous precision:
  - **Start Condition**: `measurement.levelMaxPct <= autoStartThresholdPct` (entire uncertainty interval is at or below start threshold) sustained for `startConfirmMs`.
  - **Stop Condition**: `measurement.levelMaxPct >= autoStopThresholdPct` (conservative upper bound prevents overfilling into the next step band) sustained for `stopConfirmMs`.
- Requires valid `ReedCalibrationTable` (`CalibrationStatus::CALIBRATED`) and verified threshold resolvability against calibrated step bands (`PumpConfiguration::validateForSensor()`).

### 3.3 Hydrostatic / Trapped-Air Pressure Sensor Strategy (`PRESSURE_HX710`)
- Uses calibrated continuous `waterLevelPct` (or `waterVolumePct` when `ThresholdBasis::WATER_VOLUME_PERCENT` and valid `TankConfiguration` are active):
  - **Start Condition**: `level <= autoStartThresholdPct` sustained for `startConfirmMs`.
  - **Stop Condition**: `level >= autoStopThresholdPct` sustained for `stopConfirmMs`.
- Immediately aborts/stops if `CalibrationStatus != CALIBRATED`, `STALE`, saturated, or out-of-range.

### 3.4 Sensorless Configuration (`NONE` or All Sensors Unavailable)
- Automatic start is strictly **prohibited** (`SENSOR_UNAVAILABLE`).
- If the pump is running when all sensors become unavailable or unresolved multi-sensor disagreement occurs, `PumpController` immediately stops the pump (`SENSOR_FAILURE`, `SENSOR_STALE`, or `SENSOR_DISAGREEMENT`) when `stopOnSensorFault == true`.
- Never fabricates water levels or falls back to unguarded timed pumping in Phase 4.

---

## 4. Future Phase 7 `PredictionEngine` Integration Architecture

Phase 4 defines the clean `IPredictionAdvisor` interface in [PumpTelemetry.h](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/lib/PumpController/PumpTelemetry.h) and structured `PumpSessionRecord` outputs in [PumpSession.h](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/lib/PumpController/PumpSession.h) so Phase 7 can integrate without modifying core safety boundaries.

```mermaid
flowchart LR
    SMGR["SensorManager\n(Measured Levels + Health)"] --> PC["PumpController\n(Sole Relay Authority)"]
    PC -- "Completed PumpSessionRecord\n(learningEligible flag)" --> PE["Phase 7: PredictionEngine\n(EWMA Fill Rate & Consumption)"]
    PE -- "IPredictionAdvisor\n(Advisory Recommendation Only)" --> PC
    SAFE["Phase 5: SafetyManager\n(ISafetyAuthorizer)"] <--> PC
    PC --> RELAY["IRelay (GPIO25)\nFail-Safe OFF Default"]

    style PE stroke-dasharray: 5 5
```

> [!IMPORTANT]
> **Advisory Boundary**: `IPredictionAdvisor` can only *recommend* a start or conservative runtime cap. `PumpController` and `SafetyManager` retain unconditional veto authority; predictions never bypass independent overflow, dry-run, max runtime, cooldown, or emergency stop interlocks.
