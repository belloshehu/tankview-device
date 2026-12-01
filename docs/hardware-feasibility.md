# TankView 2.0 — Hardware Feasibility Classification (Phase 14)

## 1. Classification Verdict

> **Verdict**: **Outcome B — Sufficient with Restrictions `[PROVISIONAL — pending physical on-device runtime heap benchmark]`**

This verdict is based strictly on **measured Phase 14 ELF/BIN/LittleFS build evidence** and the **physically confirmed ESP32 constraints** (`4,194,304 B` Flash, `0 B` PSRAM). No hardware migration is recommended without physical bench evidence.

## 2. Evidence Supporting Outcome B

| Dimension | Confirmed Limit | Measured Phase 14 Result | Verdict |
|---|---:|---:|---|
| Phases 1–14 Firmware (`app0`) | `1,507,328 B` (`1,472 KiB`) | `1,300,160 B` (`86.26%`, **`202.31 KiB` free**) | **FITS** Phases 1–14; **TIGHT** for Phase 15 NimBLE (`250–380 KiB` est.) |
| Static DRAM (`.data` + `.bss`) | `327,680 B` (`320 KiB`) | **`103,620 B` (`31.62%`)** (`-15,288 B` saved in Phase 14) | **HEALTHY** (`~160.8 KiB` est. pre-Wi-Fi DRAM) |
| WebUI LittleFS (`webui`) | `458,752 B` (`448 KiB`) | `88,437 B` assets / `92,977 B` total (`19.28%` / `20.27%`) | **ABUNDANT HEADROOM** (`~357 KiB` surplus!) |
| Historical LittleFS (`datafs`) | `524,288 B` (`512 KiB`) | `327,680 B` usable (`8–97` days retention) | **SUFFICIENT** with bounded ring rotation |
| Physical PCB & GPIO Preservation | Existing TankView V2 PCB | `0` pin changes, `GPIO25` fail-safe OFF preserved | **100% COMPATIBLE** |

## 3. Restrictions Required to Stay on the 4 MiB / 0 B PSRAM ESP32

1. **No concurrent BLE + heavy Web/TLS + Firebase**: Radios/features must be governed by compile-time profiles (`include/feature_config.h`) and runtime `OperatingProfile` mutual exclusion (e.g., BLE commissioning mode vs Wi-Fi/Firebase cloud mode).
2. **Phase 15 Flash Strategy Required Before Coding BLE**: With `202.31 KiB` left in `app0` and NimBLE estimated at `250–380 KiB`, Phase 15 requires an explicit user-approved decision among:
   - **Option 1 (Recommended — Keeps 4 MiB ESP32 & Dual OTA)**: Approved partition adjustment reclaiming unused `webui` surplus (`448 KiB -> 192 KiB`) + optional `datafs` trim (`512 KiB -> 384 KiB`), growing `app0` and `app1` from `1,472 KiB -> 1,664 KiB` (`~394 KiB` free in `app0`).
   - **Option 2 (Zero Partition Change)**: Build separate compile-time feature profiles (`LOCAL_WEB` vs `MOBILE_BLE`).
   - **Option 3 (Hardware Upgrade — Only if Bench Heap Fails)**: Migrate to an 8 MiB/16 MiB Flash (or ESP32-S3) module **only** if physical runtime heap benchmarks prove RAM exhaustion under target load.

## 4. Mandatory Physical Hardware Measurements Still Required to Finalize Verdict

Before converting this provisional verdict to a final production sign-off:
1. Boot the compiled Phase 14 firmware on the physical TankView PCB (with user approval to flash).
2. Capture `[RES]` Serial output and `GET /api/v1/system/resources` across:
   - Cold boot + Wi-Fi AP/STA active
   - 4 concurrent WebSocket clients + REST polling + CSV export
   - 24-hour physical soak (`minimumFreeHeapBytes`, `largestFreeBlockBytes`, per-task `uxTaskGetStackHighWaterMark`, Core 1 loop jitter).
