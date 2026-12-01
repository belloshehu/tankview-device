# TankView 2.0 — Predictive Intelligence & Fallback Visualization

**Implementations:** [PredictionWidgets.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/components/prediction/PredictionWidgets.tsx), `PredictiveTankVisualization` in [SensorVisualizations.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/components/tank/SensorVisualizations.tsx)

---

## 1. Predictive Fallback Visualization Flow

```mermaid
flowchart TD
    Sens["Primary Sensor Invalid / Faulty"] --> CheckSec{"Backend selected\nsecondary sensor?"}
    CheckSec -->|Yes| SecView["Show Secondary Physical Sensor\n(e.g. Float Switch) + DEGRADED alert"]
    CheckSec -->|No| CheckPred{"prediction.estimatedWaterLevelPct != null\nAND confidenceLevel != UNAVAILABLE?"}
    CheckPred -->|No| Unk["Render Neutral UNKNOWN Tank\n& Unavailable Prediction Cards"]
    CheckPred -->|Yes| CheckSpread{"Uncertainty Band\n(upper - lower) <= 45%?"}
    CheckSpread -->|No| Unk
    CheckSpread -->|Yes| Adv["Render Hatched Translucent Tank\n+ Shaded Uncertainty Band\n+ Explicit ADVISORY ONLY Banner\n(Physical predictive pumping DISABLED)"]
```

---

## 2. Model States, ETA & Refill Windows

- Supports all 8 backend model states (`UNTRAINED`, `COLLECTING_DATA`, `LEARNING`, `READY`, `DEGRADED`, `STALE`, `INVALIDATED`, `DISABLED`) with plain-English operator explanations and native `<progress>` learning sample bars.
- `TimeToFullCard` displays remaining duration, lower/upper duration bounds, estimate age, and approximate wall-clock completion time **only** when `systemTime.timeValidity === 'VALID_SYNCED'` (explicitly marked advisory, not guaranteed).
- `NextRefillCard` renders duration intervals (`4h – 6h`) without requiring synchronized wall-clock time and never invents an exact clock timestamp when the backend provides only a range.
