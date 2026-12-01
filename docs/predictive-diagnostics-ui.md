# TankView 2.0 — Predictive Intelligence Diagnostics & Historical Faults UI (Phase 13)

## 1. Predictive Diagnostics (`#/predictions`)

Implemented as a lazy-loaded module (`PredictionsDiagnosticsPage`, `2.22 KiB` gzipped) consuming `GET /api/v1/predictions`, `GET /api/v1/predictions/models`, `GET /api/v1/predictions/diagnostics`, and `POST /api/v1/predictions/reset`:
- **Advisory-Only Disclosure**: Explicitly states that predictive intelligence never overrides safety interlocks and `physicalPredictivePumpingEnabled = false`.
- **Model Readiness Breakdown**: Displays overall state (`UNTRAINED`, `LEARNING`, `READY`, `DEGRADED`, `STALE`, `INVALIDATED`), learning sample progress (`learningSampleCount / minRequiredSamples`), model revision, age, and individual subsystem states (Filling Duration, Net Fill Rate, Float Cycle, Consumption/Depletion).
- **Accuracy, Drift & Core 0 Timing**: Displays `durationMaeSec`, `durationNormalizedMaePct`, drift/anomaly indicators (`modelDriftDetected`, `increasingFillingDuration`, `decliningNetFillRate`), and Core 0 compute/training microseconds.
- **Confirmed Model Reset**: Authorized users (`PERM_PREDICTION_RESET`) can clear learned baselines via a danger confirmation dialog (`confirmed: true`) without affecting historical logs, calibrations, or safety lockouts.

## 2. Historical Fault Management (`#/safety`)

Upgraded `SafetyPage` (`2.71 KiB` gzipped) combines real-time active safety status with a paginated **Historical Fault Register** (`GET /api/v1/history/faults`):
- Displays Confirmed vs Suspected confidence badges, severity/category filters, occurrence counts, and wall-clock or unsynced `Boot # / Seq #` timestamps.
- Preserves strict separation between **Fault Acknowledge** (operator awareness only; `clearsActiveUnsafeCondition: false`) and **Confirmed Lockout Reset** (re-evaluated by `SafetyManager`; `autoStartsPump: false`).

```mermaid
flowchart LR
    SafetyMgr["SafetyManager (Core 1)"] -->|Active Lockout & Faults| LiveCard["Active Faults Table + Ack / Confirmed Reset"]
    FaultLog["LittleFS Fault Log (Core 0)"] -->|Paginated /history/faults| HistTable["Historical Fault Register (Severity & Category Filters)"]
    PredEng["PredictionEngine (Core 0)"] -->|"/predictions/{models,diagnostics}"| PredUI["PredictionsDiagnosticsPage (MAE, Drift, Confirmed Reset)"]
```
