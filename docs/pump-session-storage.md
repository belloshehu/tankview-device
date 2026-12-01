# TankView 2.0 — Pumping Session Storage & Idempotent Finalization (Phase 6)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 6 Implemented  
**Primary Implementation**: `lib/HistoricalStorage/HistoricalPayloads.h/.cpp`, `lib/ConfigurationStorage/SafetyMetadataStore.h/.cpp`, `lib/StorageManager/StorageManager.cpp`

---

## 1. Purpose

Pumping sessions are the primary dataset for Phase 7 fill-rate and fill-duration learning as well as Phase 16 pump degradation diagnostics. Phase 6 ensures every pumping session is persisted durably, deduplicated idempotently across power-loss windows, and explicitly annotated with sensor capability, configuration revision, and data quality.

---

## 2. Pumping Session Persistence Lifecycle

```mermaid
sequenceDiagram
    participant PC as PumpController
    participant SM as SafetyManager
    participant ST as StorageManager
    participant NVS as NVS (tv_saf)
    participant LFS as LittleFS (datafs)

    PC->>SM: evaluateStart(ctx)
    SM-->>PC: SafetyDecision (ALLOWED)
    PC->>ST: persistActiveSessionStart(ActiveSessionMarker)
    ST->>NVS: Write CRC32 ActiveSessionMarker (sessionId, bootId, startMs, sensor, mode)
    alt Marker Write Fails (when required)
        NVS-->>ST: WRITE_FAILED
        ST-->>PC: WRITE_FAILED (Block Pump Activation!)
    else Marker Persisted
        NVS-->>ST: SUCCESS
        ST-->>PC: SUCCESS
        PC->>PC: Transition to PUMPING_* (Relay remains locked OFF in Phase 6)
        Note over PC,LFS: Pump runs until normal stop or safety trip
        PC->>ST: recordPumpSession(PersistedPumpSession)
        ST->>ST: Idempotency check (sessionId <= lastFinalizedSessionId?)
        ST->>LFS: Append CRC32-framed PersistedPumpSession (144 B)
        ST->>NVS: Update lastFinalizedSessionId & clear ActiveSessionMarker
    end
```

---

## 3. Persisted Pump Session Record (`PersistedPumpSession`, `96 B` Payload / `144 B` Frame)

| Field Group | Fields Stored | Notes |
|---|---|---|
| **Identity & Mode** | `sessionId`, `operatingMode`, `commandSource`, `stopReason` | Distinguishes Auto, Manual, Safety Trip, Emergency Stop |
| **Sensor Context** | `primarySensorType`, `secondarySensorType`, `measurementSource`, `configRevision`, `calibrationRevision` | Segments datasets across sensor swaps and recalibrations |
| **Timing** | `startBootId`, `startMonotonicMs`, `endBootId`, `endMonotonicMs`, `startWallClockEpoch`, `endWallClockEpoch`, `timeValidity`, `durationSec`, `durationKnown` | `durationKnown = false` on power-loss interrupted sessions |
| **Level & Volume** | `hasStartLevelPct`/`startLevelPct`, `hasEndLevelPct`/`endLevelPct`, `hasStartVolumeLiters`/`startVolumeLiters`, `hasEndVolumeLiters`/`endVolumeLiters`, `hasEstimatedVolumeAdded`/`estimatedVolumeAddedLiters` | Never fabricated for `FLOAT_SWITCH` or unconfigured `TankModel` |
| **Quality & Safety** | `completedNormally`, `interruptedByPowerLoss`, `safetyFaultOccurred`, `faultCode`, `dataQuality`, `timingLearningEligible`, `volumetricLearningEligible` | Explicitly separates timing vs. volumetric learning eligibility |

---

## 4. Idempotent Finalization Guarantee

Power loss can occur in the narrow window **after** `PersistedPumpSession` is appended to LittleFS (`sess_0.bin`) and **before** the NVS `ActiveSessionMarker` is cleared. To prevent duplicate or conflicting session records on the next boot:
1. `SafetyMetadataStore` persists `lastFinalizedSessionId` alongside `ActiveSessionMarker` in NVS.
2. When `StorageManager::recordPumpSession()` finalizes a session, it checks whether `session.sessionId <= lastFinalizedSessionId`; duplicate finalizations are skipped safely (`SUCCESS`, zero duplicate append).
3. During boot recovery (`recoverInterruptedSession()`), if an active marker exists whose `sessionId <= lastFinalizedSessionId`, `StorageManager` recognizes that the session was already finalized cleanly and simply clears the stale marker without writing a spurious `INCOMPLETE` duplicate.
4. Otherwise, `recoverInterruptedSession()` writes an `INCOMPLETE` session record (`interruptedByPowerLoss = true`, `durationKnown = false`, `timingLearningEligible = false`, `volumetricLearningEligible = false`), advances `lastFinalizedSessionId`, clears the marker, and notifies `SafetyManager` and `SystemHealthMonitor`.
