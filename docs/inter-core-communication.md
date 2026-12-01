# TankView 2.0 — Inter-Core Communication & Lock Ordering (Phase 7)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 7 Implemented  
**Primary Implementation**: `lib/TaskManagement/InterCoreCommunication.h`, `InterCoreCommunication.cpp`

---

## 1. Concurrency & Synchronization Rules

1. **No Bare `volatile` Thread Safety**: All cross-core sharing uses FreeRTOS queues (`xQueueCreate`/`xQueueSend`/`xQueueReceive`) and single-level copy-only mutexes (`xSemaphoreCreateMutex`) on ESP32 (and deterministic bounded ring buffers on `[env:native]`).
2. **Zero Nested Mutexes**: Every `publish*()` / `read*()` acquires at most **one** mutex, copies a fixed-size POD struct, and releases immediately. Deadlock via lock inversion is structurally impossible.
3. **Core 1 Non-Blocking Guarantee**:
   - `publishControlSnapshot()` uses a `1 ms` bounded try-lock (never `portMAX_DELAY`) and increments `lockTimeouts_` rather than blocking Core 1 if Core 0 is copying.
   - `enqueueStorageWork()` uses `timeout = 0` (non-blocking) and explicitly increments `storageOverflows_` on full queue.
4. **Automatic Stale & Outdated-Revision Rejection**: `dequeueValidRecommendation(activeConfigRevision, nowMs, outRec)` discards any recommendation whose `expiresAtMs` has passed OR whose `configRevision != activeConfigRevision`, incrementing `staleRecommendationsRejected`.

---

## 2. Inter-Core Communication Flow

```mermaid
flowchart LR
    C1["Core 1: ControlSafetyTask"] -- "Copy-Only Mutex (<=1ms)\nControlStateSnapshot (Seq + CfgRev)" --> P0["Core 0: PredictionTask"]
    C1 -- "Non-Blocking Queue [24]\nStorageWorkItem (Ovfl Tracked)" --> S0["Core 0: StorageTask"]
    P0 -- "Bounded Queue [4]\nPredictiveRecommendationRecord\n(Expiry + CfgRev Checked)" --> C1
    P0 -- "Copy-Only Mutex\nPredictionTelemetrySnapshot" --> D0["Core 0: DisplayUiTask"]
    S0 -- "Copy-Only Mutex\nStorageTelemetrySnapshot" --> C1 & D0
    D0 -- "Bounded Queue [8]\nUiActionMessage" --> C1
```

---

## 3. Emergency Shutdown Priority Path (Lock-Free & Queue-Free)

```mermaid
flowchart TD
    TRIG["Critical Fault / SW1+SW2 Chord /\nOverflow / Watchdog (Core 1)"] --> SM["SafetyManager::invokeImmediateShutdown()"]
    SM --> CB["onSafetyImmediateShutdown()\nZERO Mutexes | ZERO Queues | ZERO Flash/I2C I/O"]
    CB --> PC["PumpController::emergencyStop()\nBypasses PumpCommandQueue Directly"]
    PC --> RLY["Esp32Relay::forceOff()\nDrives GPIO25 LOW Immediately"]
    style CB fill:#fee,stroke:#c00,stroke-width:2px
    style RLY fill:#fee,stroke:#c00,stroke-width:2px
```

Neither `StorageTask` nor `DisplayUiTask` nor `PredictionTask` can ever hold any lock or queue resource required by emergency shutdown.
