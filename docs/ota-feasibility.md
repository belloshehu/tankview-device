# TankView 2.0 — OTA Feasibility & Flash Partition Assessment

## 1. Existing 4 MiB Partition Layout (`partitions/tankview_4mb.csv` — Unchanged)

| Partition | Type / SubType | Offset | Size | Purpose |
|---|---|---:|---:|---|
| Bootloader + PT | System | `0x1000` / `0x8000` | `36 KiB` | Prebuilt Arduino-ESP32 bootloader (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=1`) + partition table |
| `nvs` | `data/nvs` | `0x9000` | `32 KiB` (`32,768 B`) | Config, auth, network, TLS, OTA floor, calibrations, safety metadata, BLE bonds, `tv_mfg` |
| `otadata` | `data/ota` | `0x11000` | `8 KiB` (`8,192 B`) | Dual-slot boot selection & pending-verify rollback metadata |
| `app0` | `app/ota_0` | `0x20000` | **`1,664 KiB` (`1,703,936 B`)** | Active / inactive application slot 0 |
| `app1` | `app/ota_1` | `0x1C0000` | **`1,664 KiB` (`1,703,936 B`)** | Inactive / active application slot 1 |
| `webui` | `data/spiffs` | `0x360000` | `192 KiB` (`196,608 B`) | Isolated read-only gzipped Preact dashboard (`106.84 KiB` staged = `55.6%`) |
| `datafs` | `data/spiffs` | `0x390000` | `384 KiB` (`393,216 B`) | Persistent history logs, learned models (`formatOnFail=false`, preserved across OTA) |
| `coredump` | `data/coredump` | `0x3F0000` | `64 KiB` (`65,536 B`) | Crash forensics |
| **Total** | — | — | **`4,194,304 B` (`4 MiB`)** | Exact 100% allocation within physical 4 MiB flash |

## 2. Feasibility Conclusions
- **Dual-Slot OTA Verdict**: **FEASIBLE on the existing `4 MiB` ESP32 without modifying `partitions/tankview_4mb.csv`.**
  - Both `app0` and `app1` provide `1,664 KiB` (`1,703,936 B`).
  - **Measured Phase 17 Builds `[COMPILE-TIME]`**:
    - `esp32dev`: ELF Flash `1,621,321 B` (`95.2%`), `firmware.bin` **`1,627,904 B`** (`1,589.75 KiB`, `95.54%`, **`76,032 B` / `74.25 KiB` free**), static DRAM **`123,896 B`** (`37.8%`).
    - `esp32dev_prod`: ELF Flash `1,619,505 B` (`95.0%`), `firmware.bin` **`1,626,080 B`** (`1,587.97 KiB`, `95.43%`, **`77,856 B` / `76.03 KiB` free**), static DRAM **`123,888 B`** (`37.8%`).
  - Both images fit cleanly inside dual `1,664 KiB` `app0`/`app1` OTA slots without modifying `partitions/tankview_4mb.csv`. However, utilization sits `0.43%–0.54%` above the `95%` soft headroom threshold in `scripts/resource_budget.mjs`, meaning future Phase 19 Firebase integration (`45–85 KiB` est.) will require compile-time profile separation (`ENABLE_BLE=0`) or symbol pruning.
  - Native ESP-IDF `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=1` provides genuine bootloader-enforced rollback.
- **SRAM Constraint (`0 B` PSRAM)**:
  - Measured live `LOCAL_WEB` free internal heap on `TV-035DEC`: **`31,452 B`** (largest contiguous block **`29,684 B`**).
  - OTA MUST stream in fixed `2,048 B` chunks (`Esp32HttpServerTransport::staticChunkBuf_`), pause BLE & non-admin WebSockets via `UpdateSafetyPolicy`, and avoid loading any firmware image into RAM.
- **BLE OTA Verdict**: **DEFERRED / NOT IMPLEMENTED.** With `512 B` logical BLE payloads and `~31 KiB` free heap, transferring a `~1.6 MB` binary over BLE GATT is slow (`>15–30 min`) and fragile. BLE exposes firmware version, OTA capability flags, update status, progress, and recovery status via opcodes `0x76–0x78` (0 new GATT characteristics), while bulk transfer runs over authenticated HTTP/HTTPS streaming.
- **Filesystem (`webui` / `datafs`) Interaction**:
  - Application OTA writes ONLY to the inactive `app0`/`app1` partition; `datafs` (historical logs, learned models, maintenance records) is never erased.
  - Application rollback does **not** automatically roll back `webui`; `release-manifest.json` includes `webuiAssetManifestSha256` and `GET /api/v1/device` exposes `apiVersion` so incompatible frontend/API mismatches are detected and recoverable via authorized USB `esptool.py` flash to `0x360000`.
