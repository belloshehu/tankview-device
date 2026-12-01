# TankView 2.0 — Selected Learning Algorithms & Engineering Justification (Phase 7)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 7 Implemented  
**Primary Implementation**: `lib/LearningModels/OnlineStatistics.h/.cpp`

---

## 1. Selected Algorithms

All four Phase 7 models share the pure C++11, zero-heap `OnlineStatistics` engine (`lib/LearningModels/OnlineStatistics.h/.cpp`):

| Technique | Mathematical Basis | Role in TankView 2.0 | Memory Cost |
|---|---|---|---|
| **Welford Online Mean & Variance** | $\mu_n = \mu_{n-1} + \frac{x_n - \mu_{n-1}}{n}$, $M_{2,n} = M_{2,n-1} + (x_n - \mu_{n-1})(x_n - \mu_n)$ | Numerically stable incremental mean, variance, and prediction interval widths without storing raw history | `16 B` / accumulator |
| **Recency-Weighted EWMA** | $\hat{x}_n = \alpha x_n + (1 - \alpha)\hat{x}_{n-1}$ ($\alpha = 0.20$) | Smoothly adapts to gradual seasonal or mechanical changes while damping single-cycle noise | `4 B` / accumulator |
| **Fixed-Window Rolling Median & MAD** | 16-sample circular window sorted via in-place insertion sort; $\text{MAD} = \text{median}(\|x_i - \tilde{x}\|)$ | Robust outlier detection ($\|x - \tilde{x}\| > k \cdot 1.4826 \cdot \text{MAD}$) resistant to corrupted or interrupted cycles | `68 B` / accumulator |
| **Consecutive-Shift Regime Detector** | Tracks consecutive same-sign deviations (`>= 3`) | Distinguishes isolated single-cycle anomalies (rejected) from sustained real operating shifts (flags `driftDetected` and adapts!) | `3 B` / accumulator |
| **Windowed Ordinary Least Squares (OLS) Slope** | Linear slope over chronological 16-sample ring | Detects progressive fill-duration increase or fill-rate decline for Phase 16 predictive maintenance | `0 B` extra |
| **24h × 2 Day-Type Time Buckets** | Compact `TimeBucketSummary[2][24]` (`16 B` each = `768 B`) | Captures weekday/weekend morning & evening water-usage peaks when wall-clock time is synchronized | `768 B` fixed |

---

## 2. Why Not Neural Networks or TensorFlow Lite Micro?

1. **Zero External Runtime Overhead**: TFLite Micro adds `80–200+ KiB` of flash and tens of kilobytes of tensor arena RAM on a no-PSRAM ESP32 (`320 KB` DRAM), jeopardizing Phase 8–15 Wi-Fi, HTTPS/TLS, and NimBLE headroom.
2. **Sample Efficiency on Small Embedded Datasets**: A residential water tank typically runs `2–10` fill cycles per day. Statistical online models converge usefully in `5–10` cycles (`1–3 days`), whereas neural models overfit severely on small datasets.
3. **Explainability & Safety Auditability**: Every estimate, bound, residual, outlier count, and confidence factor can be audited directly by an engineer or displayed plainly on the 128×64 GLCD.
4. **Deterministic Microsecond Execution**: Updating all four models takes microseconds in bounded fixed stack memory with zero dynamic allocation.

---

## 3. Model-by-Model Summary

- **`FillingDurationModel`**: Groups comparable fill cycles into 4 level-span/float buckets (`deep`, `standard`, `top-off`, `float/generic`), blends `60%` EWMA + `40%` rolling median, and widens early-learning intervals conservatively (`>= 30%` floor before `minSamplesForReady`).
- **`FillingRateModel`**: Estimates $R_{\text{net}} = \Delta V / \Delta t$ (`L/min`) with explicit lower/nominal/upper bounds for continuous pressure and discrete reed intervals.
- **`FloatCycleModel`**: First-class timing learner for the factory-default float switch (`CABLE_HYSTERESIS`, `FIXED_HIGH_LEVEL`, `FIXED_LOW_LEVEL`, `SUPPLEMENTARY`).
- **`ConsumptionModel`**: Adaptive pump-OFF net depletion rate (`L/h` and `%/h`) with diurnal `8.0 × MAD` tolerance and optional `24h × 2` time-of-day buckets.
