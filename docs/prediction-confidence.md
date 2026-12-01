# TankView 2.0 — Prediction Confidence & Uncertainty Methodology (Phase 7)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 7 Implemented  
**Primary Implementation**: `lib/PredictionEngine/PredictionConfidence.h`, `lib/PredictionEngine/PredictionConfidence.cpp`

---

## 1. Multi-Factor Heuristic Readiness Index

`PredictionConfidenceEvaluator` computes both a categorical `ConfidenceLevel` (`UNAVAILABLE`, `VERY_LOW`, `LOW`, `MODERATE`, `HIGH`) and a bounded `0..100` heuristic `readinessIndexPct`.

> [!IMPORTANT]
> **Not a Calibrated Probability**: `readinessIndexPct` is a deterministic engineering heuristic summarizing sample sufficiency, historical error, uncertainty width, recency, and installation verification. It MUST NEVER be interpreted as a statistical probability of correctness, and MUST NEVER override `SafetyManager` interlocks.

---

## 2. Prediction Confidence Evaluation Flow

```mermaid
flowchart LR
    IN["Model & Estimate Inputs"] --> GATE{"Untrained / Invalidated /\nDisabled / Incompatible\nConfig or Cal?"}
    GATE -- "Yes" --> UNAV["ConfidenceLevel::UNAVAILABLE\nScore = 0, meetsThreshold = false"]
    GATE -- "No" --> PTS["Weighted 100-Point Heuristic:\n1. Effective Samples (0..35 pts)\n2. Low Historical MAE (0..25 pts)\n3. Tight Bounds & Estimate Age (0..20 pts)\n4. Model Freshness <= 30d (0..10 pts)\n5. Install Verified + Feedback (0..10 pts)"]
    PTS --> PEN["Penalties:\n- Degraded sensor/model: x0.60\n- Stale model: x0.40\n- Samples < minRequired: cap <= 49"]
    PEN --> CAT["Map Category:\n>=82 & READY -> HIGH\n>=70 & READY -> MODERATE\n>=45 -> LOW | <45 -> VERY_LOW"]
```

---

## 3. Thresholds (`DEC-SEC-04`)

- Minimum readiness score for advisory predictive proposals: `70.0` (`MODERATE` or `HIGH`) AND `ModelState::READY`.
- Maximum normalized duration MAE for `ModelState::READY`: `<= 25%`.
- Maximum allowed water-level uncertainty band for predictive proposals: `<= 20%` (`±10%`).
