# TankView 2.0 — Model Persistence & Power-Loss Recovery (Phase 7)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 7 Implemented  
**Primary Implementation**: `lib/ModelPersistence/ModelPersistenceService.h`, `lib/ModelPersistence/ModelPersistenceService.cpp`

---

## 1. Dual-Slot Persistence Strategy

Learned statistical models (`FillingDurationModel`, `FillingRateModel`, `FloatCycleModel`, `ConsumptionModel` including its `2 × 24` time-of-day buckets, plus walk-forward `PredictionEvaluator` accumulators) are persisted via `ModelPersistenceService` reusing `StorageManager`'s `IFileSystem` (`datafs`) and `IKeyValueStore` (`NVS`):

- **Primary Storage**: Alternating dual-slot portable little-endian binary files on LittleFS `datafs`:
  - `/models/pred_a.bin` (odd sequences)
  - `/models/pred_b.bin` (even sequences)
  - Protected by magic `"TVMD"` (`0x54564D44`), schema version (`1`), and trailing IEEE 802.3 CRC32.
  - Serialized size: `~1.0 – 2.2 KiB` (compactly skipping empty time-of-day buckets), fitting easily inside the `64 KiB` reserved `/models/` headroom on `datafs` (`512 KiB`) without consuming the `32 KiB` NVS partition reserved for Wi-Fi and PBKDF2 users.
- **Secondary Compact NVS Header**: 16-byte revision index in `tv_pred/mdl_meta`.
- **Zero Large Stack Buffers**: `ModelPersistenceService` uses bounded member scratch buffers (`ioBuf_`, `scratchA_`, `scratchB_`) rather than allocating multi-kilobyte buffers on the `4,096 B` FreeRTOS `StorageTask` stack.
- **Wear-Conscious Checkpointing**: Checkpoints occur on Core 0 `StorageTask` only when `dirty_ == true` and `>= 300 s` (`5 min`) has elapsed since the previous save (never after every sensor reading).

---

## 2. Model Persistence & Boot Recovery Flow

```mermaid
flowchart TD
    BOOT["ESP32 Boot / Power Recovery"] --> READ["Read & CRC32-Validate\n/models/pred_a.bin and /models/pred_b.bin"]
    READ --> SLOT{"Valid Slots?"}
    SLOT -- "Both Valid" --> NEWEST["Select Slot with Higher bundleSequence"]
    SLOT -- "One Valid, One Corrupt" --> BACKUP["Recover Intact Backup Slot\n(recoveredFromBackupSlot = true)"]
    SLOT -- "None Valid" --> COLD["Start Clean Cold-Start\n(Flag corrupted / schemaMismatch if applicable)"]
    NEWEST & BACKUP --> COMPAT{"Matches Active Sensor,\nConfigRev & CalRev?"}
    COMPAT -- "No" --> INVAL["Invalidate Models\n(incompatibleConfig = true)"]
    COMPAT -- "Yes" --> RESTORE["Restore Duration, Rate, Float,\nConsumption & Error Models"]
    RESTORE --> INV_LVL["MANDATORY: Invalidate Current WaterLevelEstimate!\n(Never Restore Pre-Outage Level as Current Trusted Truth;\nNever Auto-Activate Pump!)"]
```

---

## 3. Power-Interruption Honesty Rules

1. **Never Restore Stale Water Levels**: Because power-outage duration is unknown without an external battery-backed RTC, `loadPersistedModels()` unconditionally calls `levelEstimator_.invalidateAfterPowerOutage()` (`EstimationSource::UNKNOWN`) while preserving compatible historical fill-duration/rate/cycle models.
2. **Never Auto-Start Pump**: Loading a ready model never triggers pump activation.
3. **Deliberate Model Reset**: `PredictionEngine::resetLearnedModels()` clears all in-memory models and deletes both `/models/pred_a.bin`, `/models/pred_b.bin`, and `tv_pred/mdl_meta` (gated by a `Cancel`-default confirmation dialog on the GLCD).
