# TankView 2.0 — Filling Duration Model (Phase 7)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 7 Implemented  
**Primary Implementation**: `lib/LearningModels/FillingDurationModel.h`, `lib/LearningModels/FillingDurationModel.cpp`

---

## 1. Objective

`FillingDurationModel` learns normal completed pumping durations incrementally without combining fundamentally different fill cycles blindly.

## 2. Comparable Session Grouping

Sessions are routed into four fixed comparable buckets before updating statistics:
- **Bucket 0 (`Deep fill`)**: Known start & target level with span $\ge 55\%$
- **Bucket 1 (`Standard fill`)**: Known start & target level with span $25\% \le \Delta L < 55\%$
- **Bucket 2 (`Shallow top-off`)**: Known start & target level with span $< 25\%$
- **Bucket 3 (`Float / generic`)**: Float-switch cycles or sessions without continuous start/target levels

When predicting for a specific level span, the bucket's local statistics are used once $\ge 3$ comparable samples exist; otherwise the model falls back conservatively to global statistics with wider early bounds.

## 3. Estimation, Uncertainty Bounds & Outlier Management

- **Expected duration**: Blends `60%` EWMA + `40%` rolling median (`mean` for $< 3$ samples).
- **Prediction interval**: $\text{expected} \pm 1.96 \cdot \sigma_{\text{eff}}$, where $\sigma_{\text{eff}}$ applies a conservative floor (`30%` of expected during early learning, `8%` once mature).
- **Outlier vs. Drift**: Single abnormal spikes (`> 3.5 × 1.4826 × MAD`) are rejected and counted in `outlierCount`. Three consecutive same-direction shifts trigger `driftDetected` (`ModelState::DEGRADED`) and adapt EWMA cleanly so sustained real changes (e.g., partial impeller wear or supply pressure drop) are never permanently ignored.
- **Invalidation**: Sensor type change, tank configuration change, or calibration change immediately invalidates incompatible history (`ModelState::INVALIDATED`).
