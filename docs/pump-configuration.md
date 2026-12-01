# TankView 2.0 — Pump Configuration Specification

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 4 Implemented (Compile + Native Unity Verified)

---

## 1. Configuration Structure & Explicit Units

`PumpConfiguration` ([PumpConfiguration.h](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/lib/PumpController/PumpConfiguration.h)) stores all pump control parameters with explicit physical units (`Pct`, `Sec`, `Ms`) in fixed-size POD fields.

| Field | Type | Explicit Unit | Safe Default | Validation Bounds | Purpose |
|---|---|---|---|---|---|
| `defaultMode` | `PumpMode` | enum | `PumpMode::OFF` | `OFF`, `AUTOMATIC`, `MANUAL`, `SERVICE` | Boot-time mode preference (subject to `powerRestorePolicy`) |
| `autoStartThresholdPct` | `float` | `%` (`0..100`) | `25.0f` | Finite, `0 <= start < stop <= 100` (when continuous/discrete) | Automatic fill start level for pressure/reed sensors |
| `autoStopThresholdPct` | `float` | `%` (`0..100`) | `90.0f` | Finite, `0 <= start < stop <= 100` (when continuous/discrete) | Automatic fill stop level for pressure/reed sensors |
| `thresholdBasis` | `ThresholdBasis` | enum | `FLOAT_SWITCH_STATE` | `WATER_LEVEL_PERCENT`, `WATER_VOLUME_PERCENT`, `FLOAT_SWITCH_STATE` | Basis for evaluating start/stop conditions |
| `maxContinuousRuntimeSec` | `uint32_t` | seconds | `1800` (30 min) | `1 .. 7200` (`PUMP_HARD_MAX_RUNTIME_SEC`) | Hard ceiling for any single pumping cycle |
| `maxManualRuntimeSec` | `uint32_t` | seconds | `600` (10 min) | `1 .. maxContinuousRuntimeSec` | Maximum permitted duration for a manual pump run |
| `minRestartIntervalSec` | `uint32_t` | seconds | `60` (60 s) | `5 .. 3600` | Anti-short-cycle `COOLDOWN` period after stopping |
| `startConfirmMs` | `uint32_t` | milliseconds | `3000` (3 s) | `0 .. 60000` | Sustained demand confirmation before energizing |
| `stopConfirmMs` | `uint32_t` | milliseconds | `1000` (1 s) | `0 .. 30000` | Sustained full/stop confirmation before de-energizing |
| `sensorFreshnessLimitMs` | `uint32_t` | milliseconds | `5000` (5 s) | `500 .. 60000` | Maximum permitted measurement age before `STALE` rejection |
| `stopOnSensorFault` | `bool` | flag | `true` | `true` / `false` | Forces immediate pump stop if active sensor faults/stales |
| `powerRestorePolicy` | `PowerRestorePolicy` | enum | `STAY_OFF_SAFE` | `STAY_OFF_SAFE` / `RESUME_AUTOMATIC_DELAYED` | Prevents uncontrolled immediate energization after power loss |
| `autoRestartEnabled` | `bool` | flag | `false` | `true` / `false` | Controls automatic restart after recoverable conditions |
| `faultResetPolicy` | `FaultResetPolicy` | enum | `EXPLICIT_AUTHORIZED_ONLY` | `EXPLICIT_AUTHORIZED_ONLY` / `AUTO_CLEAR_NON_CRITICAL` | Governs lockout clearing requirements |
| `dailyMaxRuntimeSec` | `uint32_t` | seconds | `14400` (4 h) | `0` (disabled) or `>= maxContinuousRuntimeSec` | Cumulative 24-hour runtime budget |
| `maxStartsPerHour` | `uint8_t` | starts/hour | `6` | `0` (disabled) or `<= 16` (`PUMP_START_WINDOW_CAPACITY`) | Sliding-window start frequency limit |
| `manualControlEnabled` | `bool` | flag | `true` | `true` / `false` | Permits/inhibits manual start commands |
| `predictiveModeEnabled` | `bool` | flag | `false` | **Must be `false` in Phase 4** | Reserved for Phase 7 (`PREDICTIVE_NOT_SUPPORTED` if `true`) |

---

## 2. Two-Stage Validation (`validateGeneral()` & `validateForSensor()`)

Configuration updates are validated **before** committing to `PumpController` or persisting to NVS:

1. **`validateGeneral()`**:
   - Rejects `predictiveModeEnabled == true` with `PumpConfigError::PREDICTIVE_NOT_SUPPORTED`.
   - Enforces `0 < maxManualRuntimeSec <= maxContinuousRuntimeSec <= 7200 s` (`INVALID_RUNTIME_LIMITS`).
   - Enforces `dailyMaxRuntimeSec == 0 || dailyMaxRuntimeSec >= maxContinuousRuntimeSec` (`INVALID_RUNTIME_LIMITS`).
   - Enforces `5 <= minRestartIntervalSec <= 3600` (`INVALID_RESTART_INTERVAL`).
   - Enforces `startConfirmMs <= 60000` and `stopConfirmMs <= 30000` (`INVALID_CONFIRM_DURATIONS`).
   - Enforces `500 <= sensorFreshnessLimitMs <= 60000` (`INVALID_FRESHNESS_LIMIT`).

2. **`validateForSensor(primaryType, floatCfg, reedCal)`**:
   - **`FLOAT_SWITCH`**: Percentage thresholds are **not required** (cable-hysteresis float uses mechanical state transitions).
   - **`NONE`**: Percentage thresholds are not enforced (automatic pumping is inhibited regardless).
   - **`PRESSURE_HX710`**: Enforces finite `0 <= autoStartThresholdPct < autoStopThresholdPct <= 100` (`INVALID_THRESHOLDS`).
   - **`RESISTIVE_REED`**: Enforces valid thresholds **and** verifies against `ReedCalibrationTable` that:
     - At least one calibrated step has `maxLevelPercent <= autoStartThresholdPct` (resolvable start step), AND
     - At least one higher calibrated step has `maxLevelPercent >= autoStopThresholdPct` and `minLevelPercent > autoStartThresholdPct` (resolvable stop step).
     - Otherwise rejects with `PumpConfigError::UNRESOLVABLE_REED_THRESHOLDS`.

---

## 3. Factory-Safe Defaults Summary

Out of the box (`PersistedSystemConfig::createFactoryDefault()`):
- Primary sensor: **`FLOAT_SWITCH`** (`FloatControlMode::CABLE_HYSTERESIS`)
- Secondary sensor: **`NONE`**
- Operating mode: **`PumpMode::OFF`**
- Power restore policy: **`STAY_OFF_SAFE`**
- `installationVerified`: **`false`**
- `maxContinuousRuntimeSec`: **`1800 s`**, `maxManualRuntimeSec`: **`600 s`**, `minRestartIntervalSec`: **`60 s`**
- `dailyMaxRuntimeSec`: **`14400 s`**, `maxStartsPerHour`: **`6`**
