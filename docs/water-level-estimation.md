# TankView 2.0 — Water-Level Estimation & Sensor Recovery Reconciliation (Phase 7)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 7 Implemented  
**Primary Implementation**: `lib/Estimation/WaterLevelEstimator.h`, `lib/Estimation/WaterLevelEstimator.cpp`

---

## 1. Bounded Water-Balance Model

When direct sensor measurements become temporarily unavailable on a calibrated continuous/discrete installation with a valid `TankModel`, `WaterLevelEstimator` integrates:

$$\hat{V}(t + \Delta t) = \hat{V}(t) + \hat{Q}_{\text{in}}\,\Delta t - \hat{Q}_{\text{out}}\,\Delta t$$

simultaneously maintaining conservative lower and upper bounds (`lowerVolumeLiters`, `upperVolumeLiters`):
- If the pump is commanded ON **without verified physical contactor/flow feedback**, the lower volume bound conservatively assumes possible zero inflow (`dVolMin += 0`) so uncertainty grows honestly instead of assuming water is entering the tank.
- Uncertainty increases continuously with elapsed estimate age and accelerates (`4×`) under unexpected conditions.
- **No Fake Clamping**: If the raw estimate drifts outside `[-15%, +115%]` of tank capacity, the total uncertainty band exceeds `40%` (`±20%`), or estimate age exceeds `PRED_MAX_ESTIMATE_AGE_SEC` (`4 h`), `WaterLevelEstimator` transitions honestly to `EstimationSource::UNKNOWN` (`unknownDueToExcessiveUncertainty = true`).
- **Float-Only Installations**: Never fabricate continuous percentage levels (`levelPctAvailable = false`, `floatCycleStateOnly = true`).

---

## 2. Water-Level Estimation Flow

```mermaid
flowchart TD
    CHK{"Direct or Secondary\nPhysical Sensor Valid?"} -- "Yes" --> RECON["Reconcile Against Prior Estimate\nCompute Residual (Measured - Estimated)\nRecord Walk-Forward Error"]
    RECON --> ANCHOR["Anchor to Physical Reading\n(Source = MEASURED; Physical Always Wins!)"]
    CHK -- "No (Sensor Unavailable)" --> FLT{"Float-Only\nInstallation?"}
    FLT -- "Yes" --> FLTOUT["Report EST_CYCLE Only\n(Zero Fabricated % or Liters)"]
    FLT -- "No (Calibrated Volumetric)" --> AGE{"Age > 4h OR\nBand > 40% OR\nOut-of-Bounds?"}
    AGE -- "Yes" --> UNK["Report EstimationSource::UNKNOWN\n(available = false, Never Pretend Reliable)"]
    AGE -- "No" --> INT["Integrate Water Balance + Uncertainty Growth\n(Source = ESTIMATED_WATER_BALANCE\nwith Lower & Upper Bounds)"]
```

---

## 3. Sensor Failure Handling & Recovery Reconciliation

```mermaid
sequenceDiagram
    participant SM as SensorManager (Core 1)
    participant PE as PredictionEngine (Core 0)
    participant WLE as WaterLevelEstimator
    participant EV as PredictionEvaluator
    participant SAF as SafetyManager (Core 1)

    SM->>PE: Primary Sensor Fails (directMeasurementValid=false)
    PE->>WLE: stepEstimate(pumpOn, fillRate, depletionRate)
    WLE-->>PE: ESTIMATED level + growing bounds (or UNKNOWN)
    PE->>SAF: Submit Advisory Recommendation (if within bounds)
    SAF-->>PE: Reject in Production (PREDICTIVE_MODE_DISABLED / NO_INDEP_PROT)
    Note over SM,SAF: Later: Physical Sensor Recovers!
    SM->>PE: Fresh Valid Physical Measurement
    PE->>WLE: anchorOrReconcileMeasured(measuredPct, measuredVol)
    WLE->>EV: recordLevelOutcome & recordVolumeOutcome (Residual)
    WLE-->>PE: Source = MEASURED (Physical Reading Takes Immediate Precedence)
```

- A valid physical measurement is **never** ignored or classified as faulty solely because it disagrees with a prediction.
- Large reconciliation residuals (`|residual| > 15%`) flag `retrainingSuggested = true` for diagnostic visibility.
