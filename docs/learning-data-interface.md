# TankView 2.0 — Read-Only Learning Data Interface for Phase 7 (Phase 6)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 6 Implemented (Read-Only Interface Prepared — Phase 7 Algorithms Not Yet Implemented)  
**Primary Implementation**: `lib/LearningDataRepository/LearningDataRepository.h`, `lib/LearningDataRepository/LearningDataRepository.cpp`

---

## 1. Purpose & Phase Boundary

Phase 6 deliberately implements **zero prediction algorithms** and keeps **predictive pumping strictly disabled** (`SafetyPolicyConfig::predictiveActivationAllowed = false`). Instead, it delivers a clean, deterministic, read-only, memory-bounded data access layer (`LearningDataRepository`) that Phase 7 (`PredictionEngine`) will consume without ever parsing raw flash files or loading the full database into ESP32 DRAM.

---

## 2. Future `PredictionEngine` Integration Architecture

```mermaid
flowchart LR
    subgraph P6["Phase 6 — Persistent Storage Layer (Implemented)"]
        SESS["sessionsLog_\n(/history/sessions)"]
        LVL["levelsLog_\n(/history/levels)"]
        FLT["floatLog_\n(/history/float-transitions)"]
        OBS["obsLog_\n(/history/observations)"]
        LDR["LearningDataRepository\n(Read-Only, Paginated Streaming,\nFilter by Sensor / ConfigRev / CalRev,\nStrict SIMULATED Exclusion)"]
    end

    subgraph P7["Phase 7 — Predictive Intelligence Engine (Future)"]
        FILL["Fill-Rate & Fill-Duration Learner\n(Timing-Only for Float; Volumetric for Calibrated)"]
        CONS["Consumption Profiler\n(Hourly Only When Wall Clock Synced)"]
        VEST["Virtual Level Estimator\n(Explicit ESTIMATED + Uncertainty)"]
        DEGR["Pump Degradation & Anomaly Detector"]
    end

    subgraph P5["Phase 5 — Safety Boundary (Active)"]
        SAFE["SafetyManager::evaluatePredictiveProposal()\n(Currently Disabled — Advisory Only in Phase 7+)"]
    end

    SESS & LVL & FLT & OBS --> LDR
    LDR -- "Paginated Fixed-Size Batches\n(No Full-DB Heap Load)" --> FILL & CONS & VEST & DEGR
    FILL & CONS & VEST --> SAFE
```

---

## 3. Paginated Query API (`LearningDataRepository`)

All queries accept a `LearningQueryFilter` and stream over rotating LittleFS segments using bounded stack buffers:

| Query Filter Field | Purpose |
|---|---|
| `filterBySensorType` / `sensorType` | Isolate sessions/observations for a single sensor technology |
| `filterByConfigRevision` / `configRevision` | Prevent mixing data across incompatible tank/threshold configurations |
| `filterByCalibrationRevision` / `calibrationRevision` | Segment training data cleanly after sensor recalibration |
| `requireTimingEligible` | Require valid, uninterrupted duration (`true` for float & continuous timing models) |
| `requireVolumetricEligible` | Require calibrated continuous/discrete sensor + valid `TankModel` |
| `includeAbnormal` | Allow diagnostic/degradation queries to inspect abnormal/interrupted sessions separately |
| `allowSimulated` | Defaults strictly to `false` — **production queries never see `DataQuality::SIMULATED` records** |
| `offsetFromNewest` / `maxResults` | Bounded pagination preventing RAM exhaustion on ESP32 (`320 KB` DRAM) |

### Available Read-Only Methods
1. `queryPumpSessions(filter, outSessions[], maxCount, outCount)` — Normal or abnormal pumping sessions.
2. `queryWaterLevels(filter, outLevels[], maxCount, outCount)` — Continuous/discrete water-level history.
3. `queryFloatTransitions(filter, outTransitions[], maxCount, outCount)` — Verified debounced float transitions and inter-cycle intervals.
4. `queryConsumptionObservations(filter, outObs[], maxCount, outCount)` — Pump-OFF net reduction / drawdown windows.
5. `computeDataQualitySummary(filter, outSummary)` — Counts total, valid, degraded, incomplete, invalid, simulated, timing-eligible, and volumetric-eligible records so Phase 7 can gate model readiness honestly.
