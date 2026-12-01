# TankView 2.0 — Storage Architecture (Phase 6)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 6 Implemented (Host Unity + ESP32 Compile Verified — Physical Flash Bench Testing Pending)  
**Primary Implementation**: `lib/StorageManager/`, `partitions/tankview_4mb.csv`

---

## 1. Design Mandate

TankView 2.0 operates **100% offline** on an ESP32 (`320 KB` DRAM, `4 MB` SPI Flash, no PSRAM). The Phase 6 storage architecture provides reliable, power-loss-aware, flash-efficient persistence for configuration, independent sensor calibrations, safety lockouts, active pump sessions, operational statistics, and bounded historical records without ever blocking critical pump safety or risking accidental data loss.

### Non-Negotiable Storage Principles
1. **Hybrid Storage Tiering**:
   - **ESP32 NVS (`Preferences` / `IKeyValueStore`)**: Compact, transactional key-value records (dual-slot A/B device configuration, independent Float/Reed/Pressure calibrations, persistent safety lockout metadata, durable active-session start marker, `bootId`, operational statistics checkpoints, and cloud sync checkpoint sequence).
   - **Dedicated LittleFS Partition (`datafs` / `IFileSystem`)**: Append-only, CRC32-framed, rotating binary historical log files (`/history/sessions`, `/history/levels`, `/history/float-transitions`, `/history/observations`, `/history/faults`, `/history/safety-events`) plus reserved directories (`/metadata`, `/models`, `/www`).
2. **Never Auto-Format on Mount Failure**: `LittleFsAdapter::mount()` strictly invokes `LittleFS.begin(false /* formatOnFail = false */, "/data", 10, "datafs")`. A mount failure sets `RECOVERY_REQUIRED` and raises a diagnostic state without ever wiping historical or operational data.
3. **Isolation From Web UI Uploads (`uploadfs`)**: Custom partition table `partitions/tankview_4mb.csv` separates `webui` (`448 KiB`, first `spiffs` subtype targeted by `pio run -t uploadfs`) from `datafs` (`512 KiB`, mounted explicitly by label `"datafs"`). Flashing dashboard updates never touches historical records or NVS configuration.
4. **Portable Little-Endian Binary Serialization**: Every persisted record is encoded with `BinaryWriter` / `BinaryReader` (`lib/StorageManager/BinaryCodec.h`) and protected by IEEE 802.3 CRC32. Raw C++ structs are never written directly to flash.
5. **Non-Blocking Safety Isolation**: Emergency shutdown (`SafetyManager::ImmediateShutdownFn`) performs **zero** flash or filesystem I/O. Routine writes pass through a bounded 24-entry RAM queue flushed on a scheduled cadence (`30 s`), while critical safety metadata writes remain strictly bounded and isolated from relay cutoff.

---

## 2. Overall Storage Architecture Diagram

```mermaid
flowchart TB
    subgraph PRODUCERS["Firmware Domain Producers"]
        SMGR["SensorManager\n(Levels & Float Transitions)"]
        PC["PumpController\n(Session Start/Stop & Runtime)"]
        SAFE["SafetyManager & FaultManager\n(Lockouts, Faults & Safety Events)"]
        CFGSVC["SensorConfigurationService\n(Config & Calibration Changes)"]
        TSVC["TimeService\n(BootID, Monotonic, Opt. Wall-Clock)"]
    end

    subgraph FACADE["Centralized StorageManager (lib/StorageManager/)"]
        direction TB
        NVS["NVS Tier (NvsKeyValueStore / MockKeyValueStore)\n- tv_cfg: Dual-Slot A/B Config + v1->v2 Migration\n- tv_cal: Independent Float / Reed / Pressure Cals\n- tv_saf: Persistent Lockout & ActiveSessionMarker\n- tv_stat: Checkpointed Lifetime Counters\n- tv_time / tv_meta: BootID & Sync Checkpoint"]
        QUEUE["Bounded RAM Write Queue [24]\n(Non-Blocking Enqueue, 30s Batch Flush,\nCritical Priority, Non-Critical Drop Policy)"]
        LFS["LittleFS Tier (LittleFsAdapter / MockFileSystem)\nPartition: datafs (512 KiB) — formatOnFail = FALSE\n- /history/sessions/ (sess_0..2.bin)\n- /history/levels/ (lvl_0..2.bin)\n- /history/float-transitions/ (flt_0..2.bin)\n- /history/observations/ (obs_0..2.bin)\n- /history/faults/ & /history/safety-events/\n- /metadata/ & /models/ (Reserved)"]
        RET["Retention & Recovery Engine\n(75% Cap, Oldest-Segment Prune, Tail CRC Repair)"]
    end

    subgraph CONSUMERS["Read-Only Consumers"]
        AGG["HistoricalAggregator\n(Streaming; Calendar Only If Synced)"]
        LDR["LearningDataRepository\n(Paginated Read-Only -> Phase 7)"]
        GLCD["GLCD MenuManager\n(Statistics & Storage Diagnostics)"]
        TEL["StorageTelemetrySnapshot\n(Future Web API / BLE / Cloud Sync)"]
    end

    CFGSVC & SAFE & PC & TSVC --> NVS
    SMGR & PC & SAFE & TSVC --> QUEUE --> LFS
    RET <--> LFS
    NVS & LFS --> AGG & LDR & GLCD & TEL
```

---

## 3. Approved 4 MB Flash Partition Table (`partitions/tankview_4mb.csv`)

Approved under `DEC-HW-02` (Option A) and configured in `platformio.ini` (`board_build.partitions = partitions/tankview_4mb.csv`, `board_build.filesystem = littlefs`):

| Partition | Type | Subtype | Offset | Size | Purpose & Isolation Role |
|---|---|---|---:|---:|---|
| `nvs` | `data` | `nvs` | `0x00009000` | `32 KiB` | Dual-slot config, 3 calibrations, safety lockout metadata, active session marker, counters, future Wi-Fi/auth (`+60%` vs. default `20 KiB`) |
| `otadata` | `data` | `ota` | `0x00011000` | `8 KiB` | Dual-slot OTA selection (`52 KiB` gap to `0x00020000` per ESP32 64 KiB app alignment) |
| `app0` | `app` | `ota_0` | `0x00020000` | `1,472 KiB` | Primary firmware slot (`+192 KiB` vs. default `1,280 KiB`) |
| `app1` | `app` | `ota_1` | `0x00190000` | `1,472 KiB` | Secondary OTA firmware slot |
| `webui` | `data` | `spiffs` | `0x00300000` | `448 KiB` | Dedicated LittleFS partition for future gzipped Preact web dashboard (`uploadfs` target) |
| `datafs` | `data` | `spiffs` | `0x00370000` | `512 KiB` | Dedicated LittleFS partition for persistent operational history (`/history/`, `/metadata/`, `/models/`); **immune to `uploadfs`** |
| `coredump` | `data` | `coredump` | `0x003F0000` | `64 KiB` | Preserved crash diagnostics (`4,096 KiB` exact total) |

---

## 4. Storage Abstractions & Mockability

All persistence logic targets abstract interfaces so 100% of storage, migration, corruption, retention, and power-loss logic is tested deterministically on `[env:native]`:

| Interface | ESP32 Target Adapter | Host Native Test Double |
|---|---|---|
| `IKeyValueStore` (`lib/StorageManager/IKeyValueStore.h`) | `NvsKeyValueStore` (`Preferences @ 2.0.0`) | `MockKeyValueStore` (fault injection: missing keys, write/read failure, byte corruption, write-count tracking) |
| `IFileSystem` (`lib/StorageManager/IFileSystem.h`) | `LittleFsAdapter` (`LittleFS`, `formatOnFail = false`, label `"datafs"`) | `MockFileSystem` (mount fail, capacity cap / `STORAGE_FULL`, write/read fail, truncated tail injection) |

### StorageResult Status Codes (`lib/StorageManager/StorageResult.h`)
All storage APIs return explicit `StorageResult` values: `SUCCESS`, `NOT_INITIALIZED`, `NOT_FOUND`, `INVALID_DATA`, `STORAGE_FULL`, `WRITE_FAILED`, `READ_FAILED`, `CORRUPTED_RECORD`, `UNSUPPORTED_SCHEMA`, `RECOVERY_REQUIRED`, and `BUSY`.

---

## 5. Optional Future Hardware Storage & Timing Interfaces

Per `DEC-HW-05`, Phase 6 does **not** assume or reserve new GPIOs for external storage or RTC hardware. The storage abstractions cleanly support future optional extensions without changing domain repositories:
- **External I2C FRAM (e.g., MB85RC256V)**: Can implement `IKeyValueStore` for high-frequency counters and active-session checkpoints (> $10^{12}$ write cycles, zero flash-cache stall).
- **External Battery-Backed RTC (e.g., DS3231)**: Integrates via `TimeService::syncWallClock(epochSec, TimeSource::EXTERNAL_RTC_FUTURE, uncertaintySec)` without modifying any historical repository.

---

## 6. Storage Health Telemetry (`StorageTelemetrySnapshot`)

`StorageManager::getTelemetry()` exposes a fixed-size read-only snapshot for GLCD Storage Diagnostics and future REST/WebSocket/BLE telemetry:
- Mount/init state (`initialized`, `kvReady`, `fsMounted`, `recoveryRequired`, `corruptedRecordsRecovered`, `activeSessionRecovered`)
- Capacity (`fsTotalBytes`, `fsUsedBytes`, `fsFreeBytes`, `fsUsagePct`)
- Write queue & wear (`pendingWrites`, `maxQueueDepth`, `droppedNonCriticalWrites`, `kvWriteCount`, `kvBytesWritten`, `fsWriteCount`, `fsBytesWritten`, `retentionPruneCount`)
- Record counts per log category (`sessionRecords`, `levelRecords`, `floatTransitionRecords`, `consumptionRecords`, `faultRecords`, `safetyEventRecords`)
- Timing & errors (`lastFlushDurationUs`, `lastSuccessfulWriteMs`, `lastError`, `cloudSyncCheckpointSeq`)
