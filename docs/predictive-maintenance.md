# TankView 2.0 — Predictive Maintenance & Advanced Fault Diagnostics (Phase 16)

**Organization**: Sightek Nigeria Limited  
**Module**: `lib/Diagnostics/` (`PredictiveMaintenanceEngine`, `OperatingBaselineManager`, `MaintenanceScheduler`, `DiagnosticTypes`)  
**Execution Context**: Event-driven & bounded periodic evaluation inside existing Core 0 `PredictionTask` (**zero new FreeRTOS tasks**, zero dynamic heap allocation).

---

## 1. Architecture & Safety Boundary

```mermaid
flowchart LR
    subgraph Core1["Core 1 (Real-Time Safety & Control)"]
        SM["SensorManager"]
        PC["PumpController"]
        SF["SafetyManager (Authoritative Interlocks)"]
    end

    subgraph Core0["Core 0 (Analytics, Maintenance & Interfaces)"]
        PE["PredictionEngine"]
        PM["PredictiveMaintenanceEngine"]
        OB["OperatingBaselineManager\n(Protected Welford + EWMA + Regression)"]
        MS["MaintenanceScheduler\n(Preventive Schedules & Verification)"]
        RM["ResourceManager\n(Pressure Deferral)"]
        API["ApiDiagnosticsRoutes\n(/api/v1/diagnostics/*, /maintenance/*)"]
        BLE["BleAdapters\n(Compact LE Diagnostics)"]
        GLCD["MenuManager\n(Maintenance Status)"]
        UI["Dashboard MaintenancePage\n(#/maintenance, Lazy Chunk)"]
    end

    SM -->|Observations| PM
    PC -->|Completed Sessions| PM
    PE -->|Residuals & Drift| PM
    RM -->|Admission / Deferral| PM
    PM --> OB
    PM --> MS
    PM -.->|Advisory Safety Evaluation Request ONLY| SF
    PM --> API
    PM --> BLE
    PM --> GLCD
    API --> UI
```

### Non-Negotiable Safety & Honesty Invariants
1. **Advisory Only**: `PredictiveMaintenanceEngine` NEVER directly controls the pump relay (`GPIO25`), NEVER clears `SafetyManager` lockouts, and NEVER auto-recalibrates sensors.
2. **Hardware Honesty**: Capabilities requiring uninstalled hardware (`motorCurrentMonitoring`, `supplyVoltageMonitoring`, `electricalPowerMonitoring`, `flowMeterVerification`, `motorTemperatureMonitoring`, `vibrationMonitoring`, `contactorAuxiliaryFeedback`, `independentDryRunHardware`, `sourceWaterSensing`) explicitly report `NOT_SUPPORTED`.
3. **Float-Switch Honesty**: In `FLOAT_SWITCH` mode, volumetric fill/depletion metrics are never fabricated; abnormal depletion reports `PARTIALLY_SUPPORTED` (binary interval analysis only).
4. **Statistical Terminology Discipline**: Findings strictly distinguish `OBSERVED_ABNORMALITY`, `STATISTICAL_ANOMALY`, `SUSPECTED_EQUIPMENT_PROBLEM`, `PROBABLE_CAUSE`, and `MAINTENANCE_RECOMMENDATION`—never claiming confirmed leaks or unmeasured pump efficiency (`pumpEfficiencySupported: false`, `remainingUsefulLifeSupported: false`).
5. **Acknowledgment Does Not Hide Active Conditions**: Acknowledging a finding (`POST /api/v1/diagnostics/findings/{id}/acknowledge`) transitions status to `ACKNOWLEDGED` with `clearsUnderlyingCondition: false`; persistent abnormalities remain visible until verified healthy observations resolve them.

---

## 2. Adaptive Baselines & Degradation Detection

`OperatingBaselineManager` (`lib/Diagnostics/DiagnosticBaseline.h/.cpp`) maintains bounded, zero-heap dual-horizon baselines (`ProtectedBaselineMetric`):
- **Long-term healthy reference** (`longMean`, Welford variance `longM2`, robust `madEwma`) with **adaptive baseline protection** so anomalous observations update `shortEwma` and the incremental linear regression slope without poisoning the healthy baseline.
- **Comparable-Session Gating (`SessionCompatibilitySignature`)**: Segments baselines automatically on sensor type, float control mode, tank geometry, config/calibration revision, or threshold changes; excludes simulated, interrupted, incomplete, or uncalibrated sessions.
- **Baseline Readiness Lifecycle**: `UNTRAINED` → `COLLECTING_DATA` → `LEARNING` → `READY` (plus `DEGRADED`, `STALE`, `INVALIDATED`).
- **24-Hour Time-of-Day Depletion Baseline (`TimeOfDayDepletionBaseline`, `192 B`)**: Active only when wall-clock time is synced (`wallClockSynced == true`).
- **Persistence & Hysteresis**: Requires `DIAG_PERSISTENCE_REQUIRED` (default `2`) consecutive abnormal observations before escalating findings, with bounded notification cooldowns and flash-wear-batched KV checkpoints.

### Default Thresholds (`MaintenanceEngineConfig`)
- Fill duration warning: `+28.0%` above baseline
- Net fill rate warning drop: `-25.0%` below baseline
- Abnormal depletion warning: `2.2x` typical pump-off depletion
- Short-cycle threshold: `<= 45 s`
- Advisory cycling rate: `>= 6 starts/hour`

---

## 3. Preventive Maintenance Scheduler & Post-Maintenance Verification

`MaintenanceScheduler` (`lib/Diagnostics/MaintenanceScheduler.h/.cpp`) tracks 8 maintenance categories (`PUMP_INSPECTION`, `PUMP_SERVICING`, `PIPE_INSPECTION`, `SENSOR_INSPECTION`, `CALIBRATION_REVIEW`, `TANK_CLEANING`, `ELECTRICAL_INSPECTION`, `CONTROLLER_INSPECTION`):
- Evaluates due/overdue state from accumulated runtime hours, pump start counts, calendar intervals (only when wall-clock synced), and persistent diagnostic findings.
- Stores bounded persisted `MaintenanceRecord` entries (`DIAG_MAX_MAINT_RECORDS`) with technician ID, notes, and linked finding ID.
- Initiates **evidence-based post-maintenance verification** (`verificationPending: true`, `clearsSafetyLockout: false`) requiring subsequent eligible healthy sessions to confirm real improvement.

---

## 4. Interfaces (REST, BLE, GLCD, Dashboard, Offline Assistant)

### 4.1 REST API (`lib/WebServer/ApiDiagnosticsRoutes.cpp`, RBAC + Rate-Limited)
| Method & Endpoint | Purpose |
|---|---|
| `GET /api/v1/diagnostics/status` | Overall & per-subsystem health indicators, baseline readiness, confidence, active/due counts, `remainingUsefulLifeSupported: false` |
| `GET /api/v1/diagnostics/capabilities` | Hardware-honest 16-capability support matrix |
| `GET /api/v1/diagnostics/findings` | Bounded active & historical diagnostic findings with suspected causes and recommended actions |
| `GET /api/v1/diagnostics/findings/{id}` | Single finding details |
| `POST /api/v1/diagnostics/findings/{id}/acknowledge` | Acknowledge finding (`clearsUnderlyingCondition: false`) |
| `GET /api/v1/diagnostics/pump-performance` | Baseline vs. recent fill duration & net accumulation rate (`observed_tank_net_accumulation_not_flow_meter`, `pumpEfficiencySupported: false`) |
| `GET /api/v1/diagnostics/sensor-performance` | Baseline vs. recent sensor noise, prediction MAE, `autoRecalibrationEnabled: false` |
| `GET /api/v1/diagnostics/depletion` | Baseline vs. recent pump-off depletion (`observed_pump_off_net_depletion_not_confirmed_leak`) |
| `GET /api/v1/diagnostics/sabidude-summary` | Structured offline assistant payload (`schemaVersion: "sabidude-diag-v1"`, `onDeviceLlm: false`, `cloudRequiredForDiagnostics: false`) |
| `GET /api/v1/maintenance/schedules` | All 8 preventive maintenance schedules with due/overdue state |
| `GET / POST /api/v1/maintenance/records` | Read bounded maintenance log or record completed maintenance |

### 4.2 BLE, GLCD & Web Dashboard
- **BLE (`lib/Ble/BleAdapters.*`, `mobile-ble-reference/`)**: Compact little-endian diagnostics/maintenance messages over existing GATT characteristics with zero new services.
- **GLCD (`lib/MenuManager/MenuManager.*`)**: `MAINTENANCE_STATUS` screen displaying concise health status and due counts while always yielding to `CRITICAL_FAULT_ALERT`.
- **Web Dashboard (`dashboard/src/pages/MaintenancePage.tsx`, `#/maintenance`)**: Lazy-loaded Preact view with pure-SVG `BaselineCompareBar`, hardware-honest capability badges, finding acknowledgment, preventive schedule table, and maintenance logging form.

---

## 5. Verification Boundary

- **Verified via Compilation, Host Unit Tests & Contract Audits**: `esp32dev` firmware build, `buildfs`, native Unity suites (`test_predictive_maintenance_core`, `test_predictive_maintenance_scenarios_and_api`, `test_ble_integration_and_stress`), dashboard Vitest (`tests/maintenance-diagnostics.test.tsx`), `tsc`/`eslint`, `build_dashboard.mjs`, `mobile-ble-reference` Node protocol tests, `test_api_contract.sh`, and `resource_budget.mjs`.
- **Pending Physical Hardware Validation (Phase 18)**: Long-term real-pump hydraulic degradation curves, live ESP32 runtime heap under concurrent Wi-Fi + BLE + diagnostics load, and field sensor noise baselines.
