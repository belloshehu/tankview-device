# TankView 2.0 — Baseline & Post-Optimization Resource Audit (Phase 14)

## 1. Measurement Methodology & Honesty Policy

All metrics in this document are explicitly labeled by verification source:
- **`[MEASURED — ELF/BIN]`**: Extracted directly from `.pio/build/esp32dev/firmware.elf` (`xtensa-esp32-elf-size`, `xtensa-esp32-elf-nm`) and `.pio/build/esp32dev/firmware.bin`.
- **`[MEASURED — BUILD]`**: Measured by `scripts/build_dashboard.mjs` and `scripts/resource_budget.mjs`.
- **`[ESTIMATED]`**: Conservative engineering projections for framework runtime stacks, Wi-Fi/lwIP/TLS allocations, and future phases.
- **`[PENDING PHYSICAL HARDWARE]`**: Live on-device runtime heap (`esp_get_free_heap_size`, `esp_get_minimum_free_heap_size`, `heap_caps_get_largest_free_block`) and task stack high-water marks under full Wi-Fi + HTTP + WebSocket load.

> **Important**: The physically confirmed diagnostic-sketch free heap (`333,804 B` / ~`326 KiB`) is **NOT** treated as full-firmware runtime heap.

## 2. Firmware Flash & Static DRAM Audit

| Resource Metric | Phase 13 Baseline | Phase 14 Optimized | Delta | Utilization (`partitions/tankview_4mb.csv`) | Evidence |
|---|---:|---:|---:|---:|---|
| `app0` Partition Size | `1,507,328 B` (`1,472 KiB`) | `1,507,328 B` (`1,472 KiB`) | `0 B` | — | `[MEASURED — CSV]` |
| `firmware.bin` Size | `1,293,360 B` (`1,263.05 KiB`) | `1,300,160 B` (`1,269.69 KiB`) | `+6,800 B` (`+6.64 KiB`) | `86.26%` (`207,168 B` / `202.31 KiB` free) | `[MEASURED — BIN]` |
| Static DRAM (`.dram0.data` + `.dram0.bss`) | `118,908 B` (`116.12 KiB`) | `103,620 B` (`101.19 KiB`) | **`-15,288 B` (`-14.93 KiB`)** | **`31.62%`** of `327,680 B` (`320 KiB`) | `[MEASURED — ELF]` |
| App FreeRTOS Task Stacks (6 tasks + HTTP) | `30,720 B` (`30.00 KiB`) | `30,720 B` (`30.00 KiB`) | `0 B` (zero new tasks) | `9.38%` of `320 KiB` | `[MEASURED — CONFIG]` |
| Staged WebUI Gzipped Assets (`asset-manifest.json`) | `85.20 KiB` | `86.36 KiB` (`88,437 B`) | `+1.16 KiB` | `19.28%` of `448 KiB` `webui` | `[MEASURED — BUILD]` |
| Total Staged `data/www/` (incl. manifest JSON) | `87.38 KiB` | `90.80 KiB` (`92,977 B`) | `+3.42 KiB` | `20.27%` of `448 KiB` `webui` | `[MEASURED — BUILD]` |
| Core Initial Dashboard Shell (`i-*.js.gz`) | `48.56 KiB` | `47.94 KiB` | **`-0.62 KiB`** | Lazy-loaded routes | `[MEASURED — BUILD]` |

## 3. Largest Static DRAM Symbols (Post-Optimization ELF Audit)

Extracted via `xtensa-esp32-elf-nm --size-sort --radix=d -S .pio/build/esp32dev/firmware.elf`:

| Symbol | Phase 13 Baseline | Phase 14 Optimized | Delta | Notes |
|---|---:|---:|---:|---|
| `gWsManager` | `11,076 B` | `5,924 B` | **`-5,152 B`** | `WS_OUTBOUND_QUEUE_PER_CLIENT` `8 -> 4` |
| `gPredictionEngine` | `5,544 B` | `5,544 B` | `0 B` | Preserved full statistical & EWMA accuracy |
| `gCommandGateway` | `4,784 B` | `4,784 B` | `0 B` | Preserved audit & priority queue capacity |
| `gSafetyManager` | `4,372 B` | `4,372 B` | `0 B` | Untouched — zero safety reduction |
| `g_cnxMgr` (ESP-IDF Wi-Fi) | `3,800 B` | `3,800 B` | `0 B` | Framework static buffer |
| `gStorageManager` | `6,008 B` | `3,416 B` | **`-2,592 B`** | `STORAGE_WRITE_QUEUE_CAPACITY` `24 -> 12` |
| `gSecurityAudit` | `3,368 B` | `3,368 B` | `0 B` | Untouched — security audit intact |
| `gModelPersistence` | `8,112 B` | `3,088 B` | **`-5,024 B`** | Removed redundant dual `scratchA_`/`scratchB_` |
| `gPumpController` | `2,568 B` | `2,568 B` | `0 B` | Untouched — Core 1 FSM intact |
| `gSensorManager` | `2,128 B` | `2,128 B` | `0 B` | Untouched — universal sensing intact |
| `gAuthManager` | `1,744 B` | `1,744 B` | `0 B` | Untouched — PBKDF2-HMAC-SHA256 intact |
| `gSessionManager` | `1,540 B` | `1,540 B` | `0 B` | Untouched — RBAC sessions intact |
| `gSecurityMiddleware` | `4,008 B` | `1,384 B` | **`-2,624 B`** | `SECURITY_EVENT_LOG_CAPACITY` `24 -> 8` |
| `gTelemetryService` | `1,368 B` | `1,368 B` | `0 B` | Bounded snapshot serializer |
| `gConfigService` | `1,324 B` | `1,324 B` | `0 B` | Calibration & tank geometry service |
| `gUserManager` | `1,312 B` | `1,312 B` | `0 B` | Salted credential store |
| `gWiFiManager` | `1,248 B` | `1,248 B` | `0 B` | STA/AP state machine |
| `gApiRouter` | `1,200 B` | `1,200 B` | `0 B` | 30 REST routes |

## 4. Reproducible Audit Command

```bash
node scripts/resource_budget.mjs
```
