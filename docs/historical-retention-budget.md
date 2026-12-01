# TankView 2.0 — Historical Storage & Retention Budget (Phase 14)

## 1. `datafs` Partition Allocation (`512 KiB` LittleFS)

To protect flash wear-leveling and guarantee deterministic LittleFS commits without fragmentation stalls, `StorageManager` caps `datafs` historical usage at **75%** (`384 KiB`), reserving `64 KiB` for A/B prediction models (`ModelPersistenceService`), metadata, and crash-safe staging, leaving **`327,680 B` (`320 KiB`)** for append-only binary historical logs.

```mermaid
pie title datafs 512 KiB LittleFS Partition Budget
    "Historical Logs (Usable Ring Budget)" : 320
    "A/B Prediction Models & Metadata Reserve" : 64
    "LittleFS Wear-Leveling & GC Headroom (25%)" : 128
```

## 2. Retention Estimates by Active Sensor (`scripts/resource_budget.mjs`)

Using `140 B` average binary framed record size (record payload + timestamp + framing header + CRC32):

| Active Sensor Mode | Expected Write Cadence | Daily Storage Rate | Estimated Retention (`320 KiB` usable) | Evidence |
|---|---|---:|---:|---|
| **Float Switch** (event-driven transitions + pump sessions) | ~`24` events / day | ~`3.36 KiB / day` | **`~97 days`** | `[ESTIMATED]` |
| **Resistive / Reed Probe** (10-min stepped samples + sessions) | ~`144` records / day | ~`20.16 KiB / day` | **`~16 days`** | `[ESTIMATED]` |
| **Pressure Sensor (HX710B)** (5-min continuous samples + sessions) | ~`288` records / day | ~`40.32 KiB / day` | **`~8 days`** | `[ESTIMATED]` |

## 3. Bounded Retention & Pressure Protection

- Oldest segments rotate automatically once `datafs` approaches `75%` utilization (`StorageManager` retention policy).
- Under `ResourceManager` `PRESSURE_ELEVATED` (`>= 75%`), `PRESSURE_HIGH` (`>= 85%`), or `PRESSURE_CRITICAL` (`>= 95%`), historical export requests (`/api/v1/export/*`) are shed with `HTTP 503 RESOURCE_RESTRICTED` and history pagination is clamped (`50 -> 20 -> 10` rows) to prevent flash/RAM exhaustion.
- Async storage queue (`STORAGE_WRITE_QUEUE_CAPACITY = 12`) decouples Core 1 events from Core 0 LittleFS writes so flash erase latency never blocks safety supervision.
