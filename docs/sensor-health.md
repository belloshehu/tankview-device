# TankView 2.0 — Sensor Health & Fault Detection Specification

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 3 Implemented

---

## 1. Sensor Health State Machine

Implemented in [SensorHealth.h](../lib/SensorManager/SensorHealth.h) / [SensorHealth.cpp](../lib/SensorManager/SensorHealth.cpp):

```mermaid
stateDiagram-v2
    [*] --> UNCONFIGURED
    UNCONFIGURED --> INITIALIZING: Enabled & Configured
    UNCONFIGURED --> CALIBRATION_REQUIRED: Enabled without Valid Cal
    INITIALIZING --> CALIBRATION_REQUIRED: Cal Missing / Invalid
    INITIALIZING --> HEALTHY: Valid Cal + First Good Sample
    INITIALIZING --> UNAVAILABLE: Init / Bus Failure
    CALIBRATION_REQUIRED --> INITIALIZING: Valid Cal Applied

    HEALTHY --> DEGRADED: Transient Failure (< N) / Unstable
    DEGRADED --> HEALTHY: Clean Valid Sample
    HEALTHY --> SUSPECT: Discrepancy / Suspected Leak
    DEGRADED --> SUSPECT: Discrepancy / Suspected Leak
    SUSPECT --> HEALTHY: Discrepancy Cleared + Clean Sample

    HEALTHY --> STALE: Age > staleTimeoutMs
    DEGRADED --> STALE: Age > staleTimeoutMs
    SUSPECT --> STALE: Age > staleTimeoutMs
    STALE --> HEALTHY: Fresh Valid Sample

    DEGRADED --> FAULTY: Consecutive Failures >= N
    DEGRADED --> UNAVAILABLE: Consecutive Comm Failures >= N
    FAULTY --> HEALTHY: Consecutive Valid Samples >= M
    UNAVAILABLE --> HEALTHY: Consecutive Valid Samples >= M
```

---

## 2. Fault Handling Guarantees

1. **Immediate Exclusion of Invalid Samples**: Whenever a single sample is saturated, out-of-range, noisy, or fails communication, `measurementValid` is immediately set to `false` for that sample—even when the health state transitions first to `DEGRADED` to avoid nuisance latching on a single transient glitch.
2. **Delayed Fault Confirmation & Recovery Hysteresis**: Configurable `faultConfirmFailures` (default `3`) prevents single-sample EMI spikes from permanently faulting a sensor; configurable `recoveryConfirmSuccesses` (default `3`) requires sustained valid readings before clearing `FAULTY` or `UNAVAILABLE`.
3. **Confirmed vs. Suspected Faults**: Every measurement carries `faultConfirmed`:
   - `true` for confirmed electrical/protocol faults (`DATA_READY_TIMEOUT`, `COMM_FAILURE`, `ADC_SATURATED_*`, `OPEN_CIRCUIT`, `SHORT_CIRCUIT`, `OUT_OF_RANGE`, `STALE_MEASUREMENT`, `CALIBRATION_INVALID`).
   - `false` for suspected/advisory conditions (`SUSPECTED_PNEUMATIC_LEAK`, `SUSPECTED_DRIFT`, `DISCREPANCY_DETECTED`).
4. **No False "Stuck Sensor" Alarms**: A stable water level (constant pressure or unchanged reed step while no water is flowing) is **never** flagged as a defective sensor without independent corroborating evidence (such as active pumping or conflicting sensors).

---

## 3. Known Fault Detection Limitations

- **Float Switch Open vs. Disconnected Cable**: Without an end-of-line supervisory resistor, an open mechanical float switch and a severed cable produce the same logic level on `GPIO39`.
- **Reed Endpoints**: If a customer's reed ladder uses `0 Ω` or open circuit as a valid empty/full step, electrical short/open detection is automatically suppressed at that endpoint.
- **Two-Sensor Disagreement**: When only two sensors disagree (e.g., pressure says `96%`, float says `< 90%`), software cannot determine which sensor is wrong; `SensorConsistencyEvaluator` marks `unresolvedDisagreement = true` and `suspectedCulprit = NONE`.
- **Pneumatic Micro-Leaks**: Without pump-activity context (Phase 4/7), slow negative pressure decay in a trapped-air tube can resemble slow water consumption and is therefore flagged strictly as `SUSPECT`, never as a confirmed fault.
