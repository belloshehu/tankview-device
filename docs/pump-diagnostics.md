# TankView 2.0 — Pump Diagnostics, Sensor Safety & Abnormal Filling Detection

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 5 Implemented (Compile + Native Unity Verified)

---

## 1. Sensor-Specific Safety Handling

```mermaid
flowchart TD
    POLL["SensorManager::poll()"] --> SLOT["Inspect Primary, Secondary & Threshold Slots"]
    SLOT --> OVF{"Any valid HIGH float\ntriggered while pumping?"}
    OVF -- "Yes" --> OVF_STOP["OVERFLOW_RISK_HIGH_LEVEL (CRITICAL)\nImmediate Shutdown\n(NEVER ignored for lower pressure/reed!)"]
    OVF -- "No" --> DIS{"Unresolved multi-sensor\ndisagreement?"}
    DIS -- "Yes" --> DIS_LOCK["SENSOR_DISAGREEMENT (CRITICAL)\nImmediate Shutdown + LOCKOUT"]
    DIS -- "No" --> SLESS{"All sensors\nunavailable?"}
    SLESS -- "Yes" --> SLESS_STOP["ALL_SENSORS_UNAVAILABLE (ERROR)\nStop Pump & Inhibit Auto Start"]
    SLESS -- "No" --> SEC{"Secondary sensor\nfailover active?"}
    SEC -- "Yes" --> DEG["SafetyState::DEGRADED\nCap runtime <= 900 s\nLog primary sensor fault"]
    SEC -- "No" --> TECH["Apply Technology-Specific Rules:\n- Float: chatter, freq > 8/min, max runtime\n- Reed: invalid R, ADC sat, step bounds\n- Pressure: DRDY timeout, sat, jump > 25%,\n  drift/leak suspicion (stable != fault)"]
```

### Technology-Specific Invariants
- **Float Switch (Factory Default)**: Never fabricates percentages; does not assume open circuit is distinguishable from disconnection without supervised wiring; prolonged fill-request triggers `FLOAT_RUNTIME_EXCEEDED` (never mislabeled as confirmed dry running or confirmed float failure).
- **Resistive Reed Ladder**: Evaluates using discrete step intervals and `reedStepTimeoutSec` (`300 s`); never requires continuous motion between steps and never misclassifies valid endpoint resistance as a wiring short/open.
- **HX710B Pressure Sensor**: Distinguishes communication timeouts, 24-bit saturation, out-of-range readings, and implausible step jumps (`> 25%`) from normal stable constant pressure (which is **never** declared a fault).

---

## 2. Abnormal Filling Detection (`FillingProgressEvaluator`)

Implemented in [FillingProgressEvaluator.h](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/lib/PumpDiagnostics/FillingProgressEvaluator.h) / [FillingProgressEvaluator.cpp](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/lib/PumpDiagnostics/FillingProgressEvaluator.cpp):

```mermaid
flowchart TD
    RUN["Pump Enters RUNNING"] --> BASE["Record initial baseline level,\nuncertainty & runStartMs"]
    BASE --> DUR{"elapsedSec >=\nmaxPermittedRuntimeSec?"}
    DUR -- "Yes" --> MAX["FILLING_DURATION_EXCEEDED /\nFLOAT_RUNTIME_EXCEEDED (CRITICAL)"]
    DUR -- "No" --> CAT{"Sensor Category?"}
    CAT -- "BINARY_THRESHOLD\n(Float-Only)" --> FLT_OK["No continuous slope math\nRely on bounded runtime &\nverified float transitions"]
    CAT -- "CONTINUOUS / DISCRETE" --> GRACE{"elapsedSec >=\nstartupGracePeriodSec (60 s)?"}
    GRACE -- "No" --> WAIT["Grace period (priming/pipe fill)"]
    GRACE -- "Yes" --> DROP{"Level dropped >\nunexpectedDropThresholdPct (3%)\n+ uncertainty?"}
    DROP -- "Yes" --> DEC["UNEXPECTED_LEVEL_DECREASE\n(ERROR / PROBABLE) -> Stop & Lockout"]
    DROP -- "No" --> WIN{"Observation window elapsed?\n(180 s pressure / 300 s reed)"}
    WIN -- "No" --> MON["Continue monitoring"]
    WIN -- "Yes" --> RISE{"Measurable rise >=\nminExpectedRisePct (2%)?"}
    RISE -- "delta <= 0" --> NO_RISE["WATER_LEVEL_NOT_INCREASING\n(ERROR / SUSPECTED) -> Stop & Lockout"]
    RISE -- "0 < delta < min" --> SLOW["FILLING_PROGRESS_INSUFFICIENT\n(ERROR / SUSPECTED) -> Stop & Lockout"]
    RISE -- "Sufficient" --> ROLL["Roll window forward\nUpdate baseline"]
```

> [!IMPORTANT]
> **Honest Attribution**: Insufficient filling progress (`SUSPECTED`) is **never** automatically labeled as confirmed dry running. Possible causes include pump mechanical/electrical failure, source depletion, pipe leakage, closed/blocked valves, heavy concurrent outflow, or sensor faults.

---

## 3. Extensible Dry-Run & Pump Feedback Interfaces

- **Dry-Run Protection ([DryRunProtectionInterface.h](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/lib/PumpDiagnostics/DryRunProtectionInterface.h))**: Supports future `SOURCE_WATER_LEVEL_SENSOR`, `FLOW_SENSOR`, `PUMP_CURRENT_SENSOR`, `MOTOR_PROTECTION_RELAY`, `PRESSURE_FEEDBACK`, and `DEDICATED_DRY_RUN_DEVICE`. On current TankView V2 hardware, `UnavailableDryRunProvider` explicitly reports `hardwareAvailable = false` and `DryRunStatus::UNAVAILABLE`.
- **Pump & Relay Feedback ([PumpFeedbackInterface.h](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/lib/PumpDiagnostics/PumpFeedbackInterface.h))**: Supports `NOT_AVAILABLE`, `COMMANDED_OFF`, `COMMANDED_ON`, `VERIFIED_OFF`, `VERIFIED_ON`, `FEEDBACK_MISMATCH` plus electrical overload/underload/voltage faults. On current TankView V2 hardware, `UnavailablePumpFeedbackProvider` explicitly reports `NOT_AVAILABLE` — commanding `GPIO25` LOW does **not** prove physical relay/contactor contacts opened.
