# TankView 2.0 — Net Filling Rate Model (Phase 7)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 7 Implemented  
**Primary Implementation**: `lib/LearningModels/FillingRateModel.h`, `lib/LearningModels/FillingRateModel.cpp`

---

## 1. Net Tank Filling Rate vs. Pump Discharge Flow

For calibrated `PRESSURE_HX710` (continuous) and `RESISTIVE_REED` (discrete interval) sensors with a valid `TankModel`, `FillingRateModel` estimates:

$$R_{\text{net}} = \frac{\Delta V_{\text{observed}}}{\Delta t_{\text{fill}}} \quad (\text{L/min})$$

Because household water consumption, pipe leakage, or external inflow may occur simultaneously during pumping — and TankView V2 has no verified inlet flow meter populated yet — `NetFillingRateEstimate::isVerifiedPumpFlow` is **always `false`**. TankView strictly reports **observed net tank filling rate**, never unverified pump discharge flow.

---

## 2. Sensor-Specific Handling

| Sensor Technology | Volume Input | Uncertainty Representation |
|---|---|---|
| **`PRESSURE_HX710` (Calibrated)** | Continuous start/end `TankModel` volume delta ($\Delta V$) | Lower/upper bounds from sensor uncertainty % (`>= 3%`) + online `stddev` |
| **`RESISTIVE_REED` (Calibrated)** | Step-interval bounds (`endMin - startMax` to `endMax - startMin`) | Explicit `lowerLitersPerMin` and `upperLitersPerMin` intervals (`isDiscreteIntervalBased = true`) |
| **`FLOAT_SWITCH` (Uncalibrated Span)** | Not accepted (`FillingRateModel` stays untrained) | Handled honestly by `FloatCycleModel` without fabricating liters |

---

## 3. Plausibility & Degradation Checks

- Observations with missing calibration, invalid tank geometry, duration `< 10 s`, non-positive volume change, or physically implausible rates (`< 0.25 L/min` or `> 500 L/min`) are rejected and counted in `abnormalCount`.
- `isDecliningTrend()` flags sustained fill-rate decline (`>= 6` samples, negative OLS slope $> 2\%$/cycle, and recent EWMA $< 85\%$ of historical mean) as an evidence-backed anomaly indicator for future Phase 16 maintenance.
