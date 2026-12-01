# TankView 2.0 — Storage Retention, Rotation & Selective Reset (Phase 6)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 6 Implemented  
**Primary Implementation**: `lib/StorageManager/StorageRetention.h`, `lib/HistoricalStorage/HistoricalLogFile.h/.cpp`, `lib/StorageManager/StorageManager.cpp`

---

## 1. Partition & Space Reservation Policy

With `partitions/tankview_4mb.csv`:
- **`webui` (`448 KiB`)** is physically isolated for future compressed web dashboard assets (`uploadfs`).
- **`datafs` (`512 KiB`)** stores TankView operational history and future model checkpoints.
- `StorageRetentionPolicy` enforces a default ceiling of **`maxHistoryFsUsagePct = 75%`** (`~384 KiB` of `512 KiB`), leaving `25%` (`~128 KiB`) free for LittleFS wear-leveling metadata, copy-on-write directory updates, and future `/metadata/` & `/models/` growth.

---

## 2. Segment Rotation & Retention Defaults

| Parameter (`app_config.h` / `StorageRetentionPolicy`) | Default Value | Purpose |
|---|---:|---|
| `STORAGE_MAX_HISTORY_FS_USAGE_PCT` | `75%` | Hard usage threshold triggering oldest-segment pruning |
| `STORAGE_SEGMENT_MAX_BYTES` | `16,384 B` (`16 KiB`) | Per-segment file cap before rolling `seg_0 -> seg_1 -> seg_2` |
| `STORAGE_SEGMENTS_PER_CATEGORY` | `3` | Bounded rotating files per log category (`<= 48 KiB` per log) |
| `STORAGE_RAM_QUEUE_DEPTH` | `24` | Bounded non-blocking pending record queue in DRAM |
| `STORAGE_FLUSH_INTERVAL_MS` | `30,000 ms` (`30 s`) | Scheduled batch flush cadence |

---

## 3. Data Retention & Rotation Flow

```mermaid
flowchart TD
    APPEND["Flush Queued Historical Record"] --> CHECK_SEG{"Active Segment\n+ Frame > 16 KiB?"}
    CHECK_SEG -- "Yes" --> ROT["Rotate Segments:\nDrop Oldest seg_(N-1), Shift seg_(k)->seg_(k+1),\nCreate Fresh seg_0"]
    CHECK_SEG -- "No" --> CHECK_FS{"datafs Used %\n>= 75% Cap?"}
    ROT --> CHECK_FS
    CHECK_FS -- "No" --> WRITE["Append Framed Binary Record + CRC32"]
    CHECK_FS -- "Yes" --> PRUNE["Retention Priority Pruner\n(Prune Lowest-Priority Oldest Segment First)"]
    PRUNE --> ORDER["Prune Order:\n1. Water-Level Samples (lvl)\n2. Consumption Observations (obs)\n3. Float Transitions (flt)\n4. Pumping Sessions (sess)\n5. Safety Events (sevt)\n6. Fault History (fltrec)"]
    ORDER --> RETRY{"Space Reclaimed?"}
    RETRY -- "Yes" --> WRITE
    RETRY -- "No" --> FULL["Return STORAGE_FULL\n(Keep NVS Config, Calibrations & Lockouts Untouched!)"]
```

---

## 4. Preservation Priority & Selective Reset Scopes

**Never Pruned by Automatic Retention**:
1. NVS device configuration (`tv_cfg`)
2. Independent sensor calibrations (`tv_cal`)
3. Persistent safety lockouts & active-session markers (`tv_saf`)
4. Lifetime operational statistics checkpoints (`tv_stat`)

**Supported Selective Reset Scopes (`StorageManager::performReset(ResetScope)`)**:
| `ResetScope` | What Is Cleared | What Is Strictly Preserved |
|---|---|---|
| `HISTORY_ONLY` | All 6 LittleFS historical logs (`/history/*`) | Config, calibrations, lifetime stats, active safety lockout |
| `STATISTICS_ONLY` | Operational statistics counters (`tv_stat`) | Config, calibrations, history logs, safety lockout |
| `CALIBRATIONS_ONLY` | Per-sensor calibrations (`tv_cal`) | Device config, history logs, safety lockout |
| `CONFIG_TO_DEFAULTS` | Device config restored to factory `FLOAT_SWITCH` | Calibrations, history logs, unresolved safety lockout |
| `FULL_NON_SAFETY_RESET` | Config, calibrations, history, and statistics | **Unresolved critical safety lockout (`tv_saf`) remains preserved!** |
| `AUTHORIZED_SAFETY_CLEAR` | Clears safety lockout metadata ONLY after authorized safety recovery | Config, calibrations, history, statistics |
