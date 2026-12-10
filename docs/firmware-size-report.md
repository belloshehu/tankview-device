# TankView 2.0 — Firmware Size & Linker Symbol Report (Phase 18)

**Organization**: Sightek Nigeria Limited  
**Partition Constraint**: `partitions/tankview_4mb.csv` (unchanged) — `app0` = `1,703,936 B` (`1,664 KiB`), `app1` = `1,703,936 B` (`1,664 KiB`), `webui` = `196,608 B` (`192 KiB`).

---

## 1. Before-and-After Binary Comparison (`[COMPILE-TIME MEASURED]`)

| Build Profile | `firmware.bin` (B) | `%` of `1,664 KiB` `app0` | Free in `app0` | Reduction vs Phase 17 `esp32dev_prod` (`1,626,080 B`) | Static DRAM (B) | Static DRAM `%` (`320 KiB`) | Static DRAM Δ vs Phase 17 (`123,888 B`) |
|---|---:|---:|---:|---:|---:|---:|---:|
| Phase 17 `esp32dev` (Before) | `1,627,904 B` | `95.54%` | `76,032 B` (`74.25 KiB`) | Baseline dev | `123,896 B` | `37.81%` | Baseline dev |
| Phase 17 `esp32dev_prod` (Before) | `1,626,080 B` | `95.43%` | `77,856 B` (`76.03 KiB`) | `0 B` (`0.00%`) | `123,888 B` | `37.81%` | `0 B` (`0.00%`) |
| Phase 18 `esp32dev` (Dev Preserved) | `1,628,656 B` | `95.58%` | `75,280 B` (`73.52 KiB`) | `+2,576 B` (`+0.16%`) | `123,920 B` | `37.82%` | `+32 B` (`+0.03%`) |
| **Phase 18 `esp32dev_prod_connected`** | **`1,602,864 B`** | **`94.07%` (PASS `< 95%`)** | **`101,072 B` (`98.70 KiB`)** | **`-23,216 B` (`-1.43%`)** | **`110,968 B`** | **`33.86%`** | **`-12,920 B` (`-10.43%`)** |
| **Phase 18 `esp32dev_prod_wifi`** | **`1,336,256 B`** | **`78.42%` (PASS `< 80%`)** | **`367,680 B` (`359.06 KiB`)** | **`-289,824 B` (`-17.82%`)** | **`96,252 B`** | **`29.37%`** | **`-27,636 B` (`-22.31%`)** |

## 2. Per-Object Archive Proof (`xtensa-esp32-elf-size`, Before vs. `esp32dev_prod_wifi`)

| Module / Object | Phase 17 `esp32dev_prod` (`.text`) | Phase 18 `esp32dev_prod_wifi` (`.text`) | Delta |
|---|---:|---:|---:|
| `libNimBLE-Arduino.a` + `libBle.a` + `libbtdm_app` | `~260+ KiB` (`150.4` + `30.6` + BT blobs) | **`0 B`** (ignored/excluded) | **`~-260 KiB`** |
| `ApiDiagnosticsRoutes.cpp.o` | `13,723 B` | **`272 B`** (`501` stub) | **`-13,451 B`** |
| `PredictiveMaintenanceEngine.cpp.o` | `7,566 B` | **`0 B`** | **`-7,566 B`** |
| `ApiDataRoutes.cpp.o` | `23,224 B` | **`17,745 B`** | **`-5,479 B`** |
| `Phase3SensorDemoScreen.cpp.o` | `2,655 B` | **`0 B`** | **`-2,655 B`** |
| `SensorSerialDiagnostics.cpp.o` | `2,640 B` | **`0 B`** | **`-2,640 B`** |
| `DiagnosticBaseline.cpp.o` | `2,314 B` | **`0 B`** | **`-2,314 B`** |
| `MaintenanceScheduler.cpp.o` | `1,804 B` | **`0 B`** | **`-1,804 B`** |
| `SensorSimulation.cpp.o` | `1,276 B` | **`0 B`** | **`-1,276 B`** |
| `Phase2DemoScreen.cpp.o` | `836 B` | **`0 B`** | **`-836 B`** |
| `EnergyEstimator.cpp.o` | `~1.9 KiB` | **`0 B`** | **`~-1.9 KiB`** |

## 3. Embedded Dashboard (`webui` `192 KiB` Partition) Before vs. After

| Metric | Phase 17 (Full) | Phase 18 (`PROD_LITE`) | Delta |
|---|---:|---:|---:|
| Uncompressed Assets | `339,548 B` (`331.59 KiB`) | **`295,450 B` (`288.53 KiB`)** | **`-44,098 B` (`-13.0%`)** |
| Total Staged (`.gz` + manifest) | `109,407 B` (`106.84 KiB`, `55.6%`) | **`93,198 B` (`91.01 KiB`, `47.4%`)** | **`-16,209 B` (`-14.8%`)** |
| Remaining in `192 KiB` `webui` | `87,201 B` (`85.16 KiB`) | **`103,410 B` (`100.99 KiB`)** | **`+16.21 KiB` headroom** |

## 4. Dual-Slot OTA Feasibility Verdict
- **`esp32dev_prod_wifi`**: **STRONG PASS** — `78.68%` of `1,664 KiB` `app0` (**`354.76 KiB` free**) leaves ample headroom for dual-slot signed OTA (`app0`/`app1`) AND future Phase 19 Firebase REST client integration without altering `partitions/tankview_4mb.csv`.
- **`esp32dev_prod_connected`**: **PASS (Tight for Phase 19)** — `94.34%` of `1,664 KiB` `app0` (**`94.25 KiB` free**) fits dual-slot signed OTA cleanly under the `95%` guardrail, though concurrent BLE + future Firebase remains constrained by the `4 MiB` flash ceiling.

---

## 5. Phase 18.1 Domestic UX & Single-Admin Delta (`[COMPILE-TIME MEASURED]`, 2026-12-09)

Compiling out multi-user CRUD handlers (`ENABLE_MULTI_USER_MANAGEMENT=0`, `AUTH_MAX_USERS=1`), trimming non-essential WS topics, and replacing heavy Overview Chart.js imports with pure SVG domestic cards **offset** all new Phase 18.1 additions (`DomesticFaultTranslator`, `GET /api/v1/public/home`, `GET/PUT /api/v1/display/config`, temporary factory PBKDF2 login & mandatory password-change gate, domestic GLCD display settings):

| Profile / Asset | Before Phase 18.1 (`f1ff9b6`) | After Phase 18.1 | Delta | `%` of Limit |
|---|---:|---:|---:|---:|
| `esp32dev_prod_wifi` Flash | `1,342,416 B` | **`1,340,665 B`** | **`-1,751 B`** | `78.68%` of `1,664 KiB` `app0` (`354.76 KiB` free) |
| `esp32dev_prod_wifi` Static DRAM | `96,500 B` | **`96,748 B`** | `+248 B` | `29.53%` of `320 KiB` |
| `esp32dev_prod_connected` Flash | `1,608,832 B` | **`1,607,421 B`** | **`-1,411 B`** | `94.34%` of `1,664 KiB` `app0` (`94.25 KiB` free) |
| `esp32dev_prod_connected` Static DRAM | `111,608 B` | **`111,464 B`** | **`-144 B`** | `34.02%` of `320 KiB` |
| `esp32dev` (Dev) Flash | `1,628,656 B` | `1,637,949 B` | `+9,293 B` | `96.13%` of `1,664 KiB` `app0` |
| `esp32dev` (Dev) Static DRAM | `123,920 B` | `123,944 B` | `+24 B` | `37.82%` of `320 KiB` |
| `webui` Staged (`data/www/`, `PROD_LITE`) | `94,109 B` (`91.90 KiB`) | **`96,576 B` (`94.31 KiB`)** | `+2.41 KiB` (adds 6-step Setup Wizard + Display & Security pages while removing Chart.js from Home) | `49.1%` of `192 KiB` `webui` (`97.69 KiB` free) |

---

## 6. Lightweight Read-Only Web Monitor Delta (`[COMPILE-TIME MEASURED]`, 2026-12-10)

Replacing the Preact/Tailwind/Vite admin dashboard with the zero-dependency vanilla HTML/CSS/JS/SVG read-only monitor (`web/` → `data/www/index.html.gz`), compiling out all web-based administrative/mutation/WebSocket/HTTPS routes under `ENABLE_WEB_READONLY_MONITOR=1` and `ENABLE_WEBSOCKET=0` (while retaining full BLE, GLCD, Safety, Pump, Prediction, and Auth services), yielded major reductions across Flash, static DRAM, LittleFS, and runtime heap:

| Profile / Asset | Before (Phase 18.1 + HW UX Fixes) | After (Read-Only Monitor) | Delta | `%` of Limit |
|---|---:|---:|---:|---:|
| `esp32dev_prod_wifi` Flash | `1,342,393 B` | **`1,142,453 B`** | **`-199,940 B` (`-14.9%`)** | `67.0%` of `1,664 KiB` `app0` (`548.32 KiB` free) |
| `esp32dev_prod_wifi` Static DRAM | `96,772 B` | **`93,392 B`** | **`-3,380 B` (`-3.5%`)** | `28.5%` of `320 KiB` |
| `esp32dev_prod_connected` (Wi-Fi + BLE) Flash | `1,608,081 B` | **`1,416,817 B`** | **`-191,264 B` (`-11.9%`)** | `83.1%` of `1,664 KiB` `app0` (`280.39 KiB` free) |
| `esp32dev_prod_connected` Static DRAM | `111,480 B` | **`108,112 B`** | **`-3,368 B` (`-3.0%`)** | `33.0%` of `320 KiB` |
| `esp32dev` (Dev Preserved) Flash | `1,637,949 B` | `1,641,681 B` | `+3,732 B` (adds `/api/v1/public/status` alongside full dev API) | `96.3%` of `1,664 KiB` `app0` |
| `webui` Staged (`data/www/`) | `91,106 B` (`88.97 KiB`, 14 files) | **`9,548 B` (`9.32 KiB`, 2 files; `index.html.gz` = `8.80 KiB`)** | **`-81,558 B` (`-89.5%`)** | `4.86%` of `192 KiB` `webui` (`182.68 KiB` free) |
