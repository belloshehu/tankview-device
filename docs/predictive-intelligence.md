# TankView 2.0 — Predictive Intelligence Architecture (Phase 7)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 7 Implemented (Host Unity + Simulation + ESP32 Compile Verified — Physical Dual-Core & Field Validation Pending)  
**Primary Implementation**: `lib/PredictionEngine/`, `lib/LearningModels/`, `lib/Estimation/`, `lib/LearningDataValidation/`, `lib/PredictionEvaluation/`, `lib/ModelPersistence/`

---

## 1. Offline-Autonomous Intelligence Mandate

TankView 2.0 learns locally on the ESP32 (`320 KB` DRAM, `4 MB` Flash, no PSRAM) with **zero internet dependency**, zero cloud AI servers, and zero heavy ML runtimes (no TensorFlow Lite Micro or neural networks). Every model is transparent, bounded-memory, incrementally updated, and strictly subordinate to `SafetyManager` and `PumpController`.

---

## 2. Prediction Engine Architecture

```mermaid
flowchart TB
    subgraph INPUT["Validated Inputs (Core 0 Read-Only)"]
        LDR["LearningDataRepository\n(Paginated <= 8 rec/step;\nExcludes SIMULATED)"]
        CSNAP["Immutable ControlStateSnapshot\n(From Core 1 ControlSafetyTask)"]
        TSVC["TimeService\n(BootID, Monotonic, Opt. Wall-Clock)"]
    end

    subgraph ENGINE["Centralized PredictionEngine (Core 0 — lib/PredictionEngine/)"]
        VAL["LearningDataValidator\n(Integrity, Quality, CalRev/ConfigRev,\nSeparate Model Eligibility)"]
        subgraph MODELS["Explainable Statistical Models"]
            FDM["FillingDurationModel\n(Grouped EWMA + Median + Welford)"]
            FRM["FillingRateModel\n(Pressure Continuous & Reed Intervals)"]
            FCM["FloatCycleModel\n(First-Class Float Timing, Zero Fake %)"]
            CM["ConsumptionModel\n(Pump-OFF Depletion + Opt. 24hx2 Buckets)"]
        end
        subgraph EST["Estimators & Evaluation"]
            WLE["WaterLevelEstimator\n(Water-Balance + Recovery Reconciler)"]
            TTF["TimeToFullEstimator"]
            TTR["TimeToRefillEstimator"]
            CONF["PredictionConfidenceEvaluator"]
            EVAL["PredictionEvaluator\n(Walk-Forward MAE / RMSE / Coverage)"]
        end
        REC["PredictiveRecommendationRecord\n(Expiring, ConfigRev-Tagged Advisory)"]
        PERS["ModelPersistenceService\n(Dual-Slot A/B CRC32 in /models/)"]
    end

    subgraph AUTH["Core 1 — Authoritative Control & Safety"]
        SAFE["SafetyManager::evaluatePredictiveProposal()\n(Production Physical Predictive = DISABLED)"]
        PUMP["PumpController (Sole Relay Owner — GPIO25 OFF)"]
    end

    LDR & CSNAP & TSVC --> VAL --> FDM & FRM & FCM & CM
    FDM & FRM & FCM & CM --> WLE & TTF & TTR & CONF & EVAL
    WLE & TTF & TTR & CONF --> REC
    REC -- "Bounded Queue (Advisory Only)" --> SAFE --> PUMP
    FDM & FRM & FCM & CM <--> PERS
```

---

## 3. Model Learning Lifecycle

```mermaid
stateDiagram-v2
    [*] --> UNTRAINED: Cold Start / Manual Reset
    UNTRAINED --> COLLECTING_DATA: First Valid Observation
    COLLECTING_DATA --> LEARNING: >= 2 Valid Observations
    LEARNING --> READY: >= Min Samples AND\nLow Error (MAE <= 25%) AND\nLow CV AND Compatible Config
    READY --> DEGRADED: High MAE / High Variance /\nSustained Drift Detected
    DEGRADED --> READY: Stable Retraining Converges
    READY --> STALE: Model Age > 30 Days
    STALE --> READY: Fresh Compatible Observations
    UNTRAINED --> INVALIDATED: Incompatible Config / Cal / Corrupt
    COLLECTING_DATA --> INVALIDATED: Sensor / Tank / Cal Changed
    LEARNING --> INVALIDATED: Sensor / Tank / Cal Changed
    READY --> INVALIDATED: Sensor / Tank / Cal Changed
    DEGRADED --> INVALIDATED: Sensor / Tank / Cal Changed
    INVALIDATED --> COLLECTING_DATA: New Compatible Observations
```

---

## 4. Cold-Start & Zero-Contamination Guarantees

- During cold start (`UNTRAINED` / `COLLECTING_DATA`), ordinary verified sensor-based monitoring and safety supervision continue normally without requiring predictive readiness.
- Production `PredictionEngine` instances unconditionally force `allowSimulatedTraining = false`, ensuring `DataQuality::SIMULATED` records can never contaminate production models.
- Predictive maintenance anomaly flags (`increasingFillingDuration`, `decliningNetFillRate`, `increasingCycleFrequency`, `repeatedAbnormalSessions`, `increasingPredictionError`, `modelDriftDetected`) provide evidence-backed indicators for future Phase 16 without diagnosing unverified mechanical faults.
