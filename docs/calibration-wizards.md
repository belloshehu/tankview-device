# TankView 2.0 — Guided Sensor Calibration Wizards (Phase 13)

## 1. Firmware-Authoritative Calibration Contract

All sensor calibration validation, curve computation, stability checking, and persistence execute strictly inside ESP32 firmware (`ApiRouter` + `CalibrationStore`). The browser dashboard (`CalibrationWizardsPage.tsx`) acts purely as a guided operator interface:
- **Pump Interlock**: Starting calibration is blocked (`HTTP 409 PUMP_RUNNING`) while the pump is running.
- **Zero Auto-Restart**: Committing or cancelling calibration **never** starts or restarts the pump (`autoRestartsPump: false`).
- **Atomic Preservation**: Previous valid persisted calibration remains completely intact until `POST /api/v1/calibration/commit` succeeds after full firmware validation. Cancelling (`POST /api/v1/calibration/cancel`) or session timeout cleanly discards staged samples without corrupting stored calibration.
- **Sample Stability Enforcement**: `POST /api/v1/calibration/sample` rejects noisy readings (`HTTP 422 UNSTABLE_CALIBRATION_SAMPLE`) when `sampleSpread` exceeds the sensor stability threshold (`5000` counts for HX710B, `50` units for Reed).

## 2. Guided Calibration Session Lifecycle

```mermaid
sequenceDiagram
    participant Tech as Technician Browser
    participant API as ESP32 ApiRouter (Core 0)
    participant Store as CalibrationStore (NVS/LittleFS)

    Tech->>API: POST /api/v1/calibration/start {sensorType}
    API-->>Tech: 200 {sessionActive:true, sessionId, timeoutSec:300, autoRestartsPump:false}
    loop Capture Ascending Reference Points
        Tech->>API: POST /api/v1/calibration/sample {rawValue, referenceValue, sampleSpread}
        alt Unstable Spread
            API-->>Tech: 422 UNSTABLE_CALIBRATION_SAMPLE
        else Stable Sample
            API-->>Tech: 200 {samplesCollected, sampleAccepted:true}
        end
    end
    Tech->>API: GET /api/v1/calibration/preview
    API-->>Tech: 200 {previewValid, points[], rawSpan, referenceSpan, countsPerUnit}
    alt Operator Confirms
        Tech->>API: POST /api/v1/calibration/commit
        API->>Store: Persist validated calibration & increment calibrationRevision
        API-->>Tech: 200 {committed:true}
    else Operator Cancels or Timeout
        Tech->>API: POST /api/v1/calibration/cancel
        API-->>Tech: 200 {cancelled:true, previousCalibrationPreserved:true}
    end
```

## 3. Sensor-Specific Wizards
1. **Float Switch Setup Wizard (`FLOAT_SWITCH`)**: Verifies physical threshold switching (`BELOW_THRESHOLD` vs `THRESHOLD_REACHED`) and wiring role without fabricating continuous level percentages.
2. **Resistive Reed Multi-Point Wizard (`RESISTIVE_REED`)**: Captures ordered ascending resistance/ADC step points and previews discrete step transitions.
3. **HX710B Hydrostatic Pressure Wizard (`PRESSURE_HX710`)**: Captures 2 distinct ascending reference depths (e.g., `0.0 m` and known depth), validates `sampleSpread <= 5000`, displays firmware-computed `countsPerUnit` and curve preview, and requires explicit confirmation before commit.
