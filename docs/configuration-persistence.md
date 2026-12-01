# TankView 2.0 — Configuration Persistence & Dual-Slot Atomic Storage (Phase 6)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 6 Implemented (Host Unity + ESP32 Compile Verified — Physical NVS Bench Test Pending)  
**Primary Implementation**: `lib/ConfigurationStorage/DeviceConfigStore.h/.cpp`, `lib/StorageManager/NvsKeyValueStore.h/.cpp`

---

## 1. Phase 6 Evolution Over Phase 4

Phase 4 established minimal NVS configuration storage (`PersistedSystemConfig` v1 in `tankview_cfg/sys_cfg_v1`). Phase 6 upgrades configuration persistence to production-grade, power-loss-safe storage while remaining 100% backwards-compatible with `SensorConfigurationService` and existing Phase 4/5 records:

- **Portable Little-Endian Binary Codec**: Uses `BinaryWriter` / `BinaryReader` (`lib/StorageManager/BinaryCodec.h`) — never writes raw C++ structs to flash.
- **Dual-Slot A/B Transactional Writes**: Persists records alternately into NVS namespace `"tv_cfg"` keys `"cfg_a"` and `"cfg_b"` with a monotonic sequence number, length header, schema version (`2`), and IEEE 802.3 CRC32.
- **Automatic v1 -> v2 Migration**: Automatically migrates legacy Phase 4/5 `tankview_cfg/sys_cfg_v1` blobs on boot while preserving the user's selected primary/secondary sensors, tank geometry, and thresholds.
- **Unchanged-Blob Write Suppression**: `NvsKeyValueStore::putBytes()` skips flash writes whenever incoming bytes match the currently persisted slot.
- **Independent Calibration Separation**: Sensor calibrations now persist independently in `"tv_cal"` (`cal_flt`, `cal_reed`, `cal_pres`) with per-sensor `calibrationRevision` counters (see [calibration-storage.md](calibration-storage.md)).

---

## 2. Persisted Configuration Scope (`DeviceConfigurationRecord`, Schema v2)

| Domain | Persisted Fields |
|---|---|
| **Metadata** | `magic` (`0x54563230` `"TV20"`), `schemaVersion` (`2`), `slotSequence`, `configRevision`, `installationVerified` |
| **Sensors & Float** | `primarySensorType` (factory default `FLOAT_SWITCH`), `secondarySensorType`, `floatConfig` (polarity, role, control mode, debounce) |
| **Tank Geometry** | `tankShape`, `heightMm`, `capacityLiters`, `diameterMm`, `lengthMm`, `widthMm`, `sensorOffsetMm`, custom lookup points |
| **Pump Control** | `operatingModePreference` (`OFF` default), auto start/stop thresholds, max continuous runtime, daily/hourly caps, anti-short-cycle cooldown, power-restore policy (`STAY_OFF_SAFE`) |
| **Safety Policy** | Confirmation counts, recovery counts, filling progress grace & observation windows (`productionPhysicalRelayAllowed` and `predictiveActivationAllowed` remain locked `false`) |
| **Local UI & Indicators** | GLCD contrast, display sleep timeout, buzzer enable/volume preference, LED brightness/indicator policy |
| **Integrity** | IEEE 802.3 `crc32` over entire serialized header + payload |

---

## 3. Configuration Update & Dual-Slot Recovery Lifecycle

```mermaid
flowchart TD
    UPD["Config Update Request\n(SensorConfigurationService / MenuManager)"] --> VAL["1. Validate Complete Domain Invariants\n(Sensor Compatibility, Tank Bounds,\nPump Thresholds, Safety Non-Weakening)"]
    VAL -- "Invalid" --> REJ["Reject with INVALID_DATA\n(Zero Flash Write; Active State Unchanged)"]
    VAL -- "Valid" --> DIFF{"Payload Unchanged\nvs. Active Slot?"}
    DIFF -- "Yes" --> SKIP["Skip Flash Write (Wear Protection)\nReturn SUCCESS"]
    DIFF -- "No" --> ENC["2. Increment slotSequence & configRevision\nEncode Portable Little-Endian Binary + CRC32"]
    ENC --> TARGET["3. Write to INACTIVE Slot\n(If Active=cfg_a -> Write cfg_b; else cfg_a)"]
    TARGET --> COMMIT{"NVS Write\nSucceeded?"}
    COMMIT -- "No / Power Loss Mid-Write" --> ROLL["Old Active Slot Remains 100% Intact!\nNext Boot Validates Both Slots & Restores Previous Valid Slot"]
    COMMIT -- "Yes" --> DONE["New Slot Active\n(Both Slots Valid; Higher slotSequence Wins on Boot)"]
```

---

## 4. Boot Load & Corruption Fallback Order

1. Read and CRC32-validate `tv_cfg/cfg_a` and `tv_cfg/cfg_b`. If both are valid, select the slot with the higher `slotSequence`. If one is corrupted (e.g., power cut mid-save), cleanly restore the intact slot and flag `recoveredFromBackupSlot = true`.
2. If neither `v2` slot exists, check legacy Phase 4/5 `tankview_cfg/sys_cfg_v1`; if valid, migrate to `v2` preserving user sensor selection (`migratedFromV1 = true`).
3. If no config exists at all (fresh unit), apply factory defaults (`FLOAT_SWITCH`, `PumpMode::OFF`, `installationVerified = false`).
4. If stored blobs exist but are corrupted or have an unsupported future schema (`UNSUPPORTED_SCHEMA`), apply safe-OFF factory defaults, set `corruptionDetected = true`, and never auto-energize the pump.
