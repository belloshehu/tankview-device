# TankView 2.0 — Float Switch Learning (Factory-Default Sensor, Phase 7)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 7 Implemented  
**Primary Implementation**: `lib/LearningModels/FloatCycleModel.h`, `lib/LearningModels/FloatCycleModel.cpp`

---

## 1. First-Class Support Without Fabricated Volumetric Precision

`FLOAT_SWITCH` (`GPIO39`) is TankView 2.0's **factory-default sensor**. `FloatCycleModel` delivers first-class timing intelligence while enforcing strict physical honesty:
- **NEVER fabricates continuous water-level percentages (`0..100%`)** (`supportsContinuousPercent` is unconditionally `false`).
- **NEVER fabricates liters** unless calibrated physical switching heights/volumes are explicitly provided (`hasCalibratedSpanVol == true`).
- Rejects chattering, incomplete, or interrupted cycles before updating statistics.

---

## 2. Float Switch Learning Flow

```mermaid
flowchart TD
    EVT["Verified Debounced Float Event\nor Completed Float Pump Session"] --> ROLE{"FloatControlMode?"}
    ROLE -- "CABLE_HYSTERESIS\n(Separated Start/Stop)" --> SPLIT{"Fill Cycle or\nPump-OFF Depletion?"}
    ROLE -- "FIXED_LOW_LEVEL\n(Demand Switch Only)" --> DEPL_ONLY["Learn Depletion Interval\n& Refill Frequency Only\n(Fill Duration Unsupported)"]
    ROLE -- "FIXED_HIGH_LEVEL /\nSUPPLEMENTARY" --> NONE["Do Not Fabricate Cycle Timing\n(Safety Stop / Auxiliary Role Only)"]
    SPLIT -- "Completed Fill" --> FILL_ST["Update fillDurSec_ OnlineStats\n(EWMA + Median + Welford + MAD)"]
    SPLIT -- "Pump-OFF Depletion" --> DEPL_ST["Update depletionSec_ OnlineStats\n& Cycles/Day Frequency"]
    FILL_ST & DEPL_ST --> CAL{"Calibrated Switch\nSpan Volume Known?"}
    CAL -- "Yes" --> VOL["Expose Bounded Fill/Depletion L/min & L/h"]
    CAL -- "No (Default)" --> TIME["Expose Timing Intervals & Cycle Freq ONLY\n(Estimated % = UNAVAILABLE, Liters = N/A)"]
```

---

## 3. Capabilities by Float Installation Arrangement

| `FloatControlMode` | Fill Duration | Depletion Interval | Refill Frequency | Bounded Volume (If Calibrated Span) | Continuous % |
|---|---|---|---|---|---|
| `CABLE_HYSTERESIS` | **Supported** | **Supported** | **Supported** | **Optional** | Never |
| `FIXED_LOW_LEVEL` | Unsupported | **Supported** | **Supported** | Unsupported | Never |
| `FIXED_HIGH_LEVEL` | Unsupported | Unsupported | Unsupported | Unsupported | Never |
| `SUPPLEMENTARY` | Unsupported | Unsupported | Unsupported | Unsupported | Never |
