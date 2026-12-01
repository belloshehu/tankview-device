# TankView 2.0 — Water Consumption / Net Tank-Depletion Model (Phase 7)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 7 Implemented  
**Primary Implementation**: `lib/LearningModels/ConsumptionModel.h`, `lib/LearningModels/ConsumptionModel.cpp`

---

## 1. Semantic Honesty: Observed Net Tank Depletion

Without an independent outlet flow meter, tank level drops during pump-OFF periods represent **observed net tank depletion** (household draw + potential pipe leakage + evaporation minus any external inflow). Accordingly, `NetDepletionEstimate::isVerifiedHouseholdConsumption` is **always `false`**.

Observations where water level *rises* while the pump is commanded OFF (external inflow, back-feed, or unverified pump state) are rejected as abnormal rather than clamped to zero.

---

## 2. Compact Time-of-Day Buckets & Offline Fallback

- Maintains `TimeBucketSummary buckets_[2][24]` (`weekday` / `weekend` × `24` hours = `768 B` fixed RAM) storing per-bucket `sampleCount`, `ewmaLitersPerHour`, `meanLitersPerHour`, and Welford `m2`.
- Uses a wide `8.0 × MAD` tolerance on the general accumulator so natural `3–5×` diurnal swings between morning/evening peaks and overnight quiet hours are accepted cleanly without false outlier rejection.
- **When `TimeService::hasValidWallClock() == true`**:
  - Queries the active `(dayType, hour)` bucket if it has `>= 3` valid samples (`usedTimeOfDayBucket = true`); otherwise transparently falls back to the general depletion model.
  - Computes `estimatedDailyNetDepletionLiters` across the 24 hourly slots (`dailyEstimateAvailable = true`).
- **When wall-clock time is unsynchronized (default offline without external RTC)**:
  - Disables calendar/daily estimates (`dailyEstimateAvailable = false`, `usedTimeOfDayBucket = false`).
  - Continues learning general net depletion rate (`L/h` and `%/h`) and within-boot float refill intervals seamlessly.
