# TankView 2.0 — Flash Utilization & Partition Assessment (Phase 14)

## 1. Approved 4 MiB Partition Table (`partitions/tankview_4mb.csv`)

> **Policy**: `partitions/tankview_4mb.csv` was **NOT modified** in Phase 14 (`DEC-P14-01`).

| Partition | Type / Subtype | Offset | Size | % of 4 MiB | Measured / Planned Usage | Headroom Assessment |
|---|---|---:|---:|---:|---|---|
| Bootloader + Partition Table | System | `0x000000` | `64 KiB` | `1.56%` | ESP32 2nd-stage bootloader & table | Fixed |
| `nvs` | `data / nvs` | `0x009000` | `32 KiB` | `0.78%` | Device config, Wi-Fi creds, auth salts, calibration | Healthy |
| `otadata` | `data / ota` | `0x011000` | `8 KiB` | `0.20%` | Dual-slot OTA boot selector | Required for Phase 17 OTA |
| `app0` | `app / ota_0` | `0x020000` | `1,472 KiB` (`1,507,328 B`) | `35.94%` | **`1,300,160 B` (`86.26%`)** `[MEASURED]` | **`207,168 B` (`202.31 KiB`) free** — tight for Phase 15 BLE |
| `app1` | `app / ota_1` | `0x190000` | `1,472 KiB` (`1,507,328 B`) | `35.94%` | Mirror OTA rollback slot | Required for Phase 17 OTA |
| `webui` | `data / spiffs` (LittleFS) | `0x300000` | `448 KiB` (`458,752 B`) | `10.94%` | **`88,437 B` assets (`19.28%`) / `92,977 B` total (`20.27%`)** `[MEASURED]` | **`~357 KiB` unused surplus!** |
| `datafs` | `data / spiffs` (LittleFS) | `0x370000` | `512 KiB` (`524,288 B`) | `12.50%` | Bounded history logs + A/B ML models (`75%` cap) | Healthy (8–97 days retention by sensor) |
| `coredump` | `data / coredump` | `0x3F0000` | `64 KiB` | `1.56%` | Crash diagnostics & post-mortem | Preserved |
| **Total** | | | **`4,096 KiB`** (`4,194,304 B`) | **`100%`** | | |

## 2. Partition Re-Allocation Option for Phase 15 (Requires Future Approval)

Notice a decisive finding from the Phase 14 measurement:
- `webui` currently consumes only **`90.80 KiB`** of **`448 KiB`**, leaving **`~357 KiB` of idle Flash** in `webui`.
- Without replacing the 4 MiB ESP32 hardware, an **approved** Phase 15 partition adjustment (for example shrinking `webui` from `448 KiB -> 192 KiB` and `datafs` from `512 KiB -> 384 KiB`, reclaiming `384 KiB` = `+192 KiB` per OTA slot `app0`/`app1` -> **`1,664 KiB` per slot**) would expand `app0` free headroom from `202 KiB` to **`~394 KiB`**, allowing NimBLE (`250–380 KiB`) while keeping dual-slot OTA (`app0`/`app1`) intact!
- **Not applied in Phase 14** — documented here as an evidence-backed decision option before Phase 15 begins.
