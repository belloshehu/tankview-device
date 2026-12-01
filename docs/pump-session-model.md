# TankView 2.0 — Pumping Session Record Model

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 4 Implemented (Compile + Native Unity Verified)

---

## 1. Purpose

Every pumping cycle managed by `PumpController` produces an immutable `PumpSessionRecord` stored in the bounded 16-entry circular buffer `PumpSessionHistory` ([PumpSession.h](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/lib/PumpController/PumpSession.h)). This record feeds:
- **Phase 4**: GLCD Diagnostics / Pump Status (`previousRuntimeSec`, `lastStopReason`)
- **Phase 6**: Persistent `datafs` historical pumping logs
- **Phase 7**: `PredictionEngine` EWMA fill-rate learning & anomaly detection (strictly gated by `learningEligible`)

---

## 2. Complete Session Record Schema (`PumpSessionRecord`)

| Category | Field | Type | Notes |
|---|---|---|---|
| **Identity & Timing** | `sessionId` | `uint32_t` | Monotonically incrementing session counter |
| | `startTimestampMs` | `hal::TimeMs` | Monotonic start timestamp |
| | `stopTimestampMs` | `hal::TimeMs` | Monotonic stop timestamp |
| | `monotonicDurationMs` | `hal::TimeMs` | Rollover-safe `stopTimestampMs - startTimestampMs` |
| | `wallClockValid` | `bool` | `false` until RTC/SNTP synced (Phase 6/8) |
| **Control Context** | `operatingMode` | `PumpMode` | Mode active when session started (`AUTOMATIC`, `MANUAL`, etc.) |
| | `commandSource` | `PumpCommandSource` | Who initiated the session |
| | `configuredPrimarySensor` | `SensorType` | Configured primary sensor at start |
| | `activeMeasurementSource` | `SensorType` | Sensor actually supplying measurements |
| | `sensorConfigRevision` | `uint32_t` | Configuration revision snapshot |
| **Reasons** | `startReason` | `PumpTransitionReason` | `AUTO_DEMAND_DETECTED` or `MANUAL_START_REQUESTED` |
| | `stopReason` | `PumpStopReason` | Structured stop reason (18 defined values) |
| **Measurements** | `startLevelPct` | `OptionalFloat` | Populated **only** for continuous/discrete sensors (`none()` for float switch) |
| | `endLevelPct` | `OptionalFloat` | Populated **only** for continuous/discrete sensors (`none()` for float switch) |
| | `startUncertaintyPct` | `OptionalFloat` | Interval half-width at start (`none()` if N/A) |
| | `endUncertaintyPct` | `OptionalFloat` | Interval half-width at stop (`none()` if N/A) |
| | `startFloatActive` | `OptionalBool` | Populated for binary float switch sessions |
| | `endFloatActive` | `OptionalBool` | Populated for binary float switch sessions |
| | `estimatedVolumeDeltaLiters` | `OptionalFloat` | Populated only when valid calibrated `TankModel` volume is available |
| **Integrity & Learning** | `sensorHealthAtStart` | `SensorHealthState` | Health state at energization |
| | `sensorHealthAtStop` | `SensorHealthState` | Health state at de-energization |
| | `sensorSourceChanged` | `bool` | `true` if failover occurred mid-session |
| | `faultEncountered` | `bool` | `true` if any fault or E-stop ended the session |
| | `configChangedDuringSession` | `bool` | `true` if aborted by sensor/config switch |
| | `simulatedSession` | `bool` | `true` if `MeasurementSource::SIMULATED` or non-physical relay |
| | `normalCompletion` | `bool` | `true` only on `TARGET_LEVEL_REACHED` or `FLOAT_SWITCH_STOP` |
| | `learningEligible` | `bool` | Strict eligibility flag for Phase 7 `PredictionEngine` |
| | `physicalOperationVerified` | `bool` | `false` in Phase 4 (requires contactor/flow feedback in hardware) |

> [!IMPORTANT]
> **Measurement Honesty**: Float-switch sessions record `startFloatActive` and `endFloatActive` and strictly keep `startLevelPct == none()` and `endLevelPct == none()`. TankView never fabricates `0%` or `100%` levels for binary float switches.

---

## 3. Pumping Session Lifecycle Diagram

```mermaid
flowchart TD
    START["Enter RUNNING\n(Relay Energized)"] --> OPEN["Open activeSession_:\nStamp sessionId, startTimestampMs,\nmode, source, configRevision,\nsensor snapshots (OptionalFloat/Bool)"]
    OPEN --> MON["Monitor every PumpController::tick()\nTrack source changes, faults,\nmonotonic elapsed duration"]
    MON --> STOP["Stop Condition or Fault\n(Relay Forced OFF)"]
    STOP --> FINAL["Finalize PumpSessionRecord:\nCompute monotonicDurationMs\nCapture end snapshots & stopReason"]
    FINAL --> ELIG{"Learning Eligible?\nnormalCompletion &&\n!faultEncountered &&\n!sensorSourceChanged &&\n!configChangedDuringSession &&\n!simulatedSession &&\nhealthy start & stop"}
    ELIG -- "Yes" --> SET_T["learningEligible = true"]
    ELIG -- "No" --> SET_F["learningEligible = false"]
    SET_T & SET_F --> PUSH["Push to PumpSessionHistory\n(16-entry circular buffer)\nEmit PUMP_SESSION_RECORDED"]
```

---

## 4. `learningEligible` Strict Criteria

A completed session sets `learningEligible = true` **only** when ALL of the following hold:
1. `normalCompletion == true` (`TARGET_LEVEL_REACHED` or `FLOAT_SWITCH_STOP`)
2. `faultEncountered == false`
3. `sensorSourceChanged == false`
4. `configChangedDuringSession == false`
5. `simulatedSession == false`
6. `sensorHealthAtStart == SensorHealthState::HEALTHY` and `sensorHealthAtStop == SensorHealthState::HEALTHY`
7. `monotonicDurationMs > 0`
