# TankView 2.0 — Performance, Resource & Prediction Accuracy Benchmarks (Phase 10 Updated)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 10 Compile & Host-Simulation Verified — **Physical Dual-Core, Wi-Fi RF, HTTPS/TLS & On-Chip PBKDF2 Timing Pending Phase 18**

---

## 1. Firmware Binary Size & Static RAM Progression (`esp32dev`)

| Milestone | RAM Used | RAM % (`320 KiB`) | Flash Used | Flash % | Delta vs. Prev |
|---|---:|---:|---:|---:|---|
| Phase 1 Baseline | `21,032 B` | `6.4%` | `233,289 B` | `17.8%` (of `1,280 KiB`) | — |
| Phase 2 HAL + ST7567 | `24,016 B` | `7.3%` | `310,441 B` | `23.7%` (of `1,280 KiB`) | `+2,984 B` RAM / `+77,152 B` Flash |
| Phase 3 Universal Sensors | `28,372 B` | `8.7%` | `341,589 B` | `26.1%` (of `1,280 KiB`) | `+4,356 B` RAM / `+31,148 B` Flash |
| Phase 4 Pump FSM & UI | `32,452 B` | `9.9%` | `367,905 B` | `28.1%` (of `1,280 KiB`) | `+4,080 B` RAM / `+26,316 B` Flash |
| Phase 5 Safety & Faults | `36,964 B` | `11.3%` | `392,737 B` | `30.0%` (of `1,280 KiB`) | `+4,512 B` RAM / `+24,832 B` Flash |
| Phase 6 Persistent Storage | `43,108 B` | `13.2%` | `456,681 B` | `30.3%` (of `1,472 KiB`) | `+6,144 B` RAM / `+63,944 B` Flash |
| Phase 7 Predictive + Multicore | `57,788 B` | `17.6%` | `489,721 B` | `32.5%` (of `1,472 KiB`) | `+14,680 B` RAM / `+33,040 B` Flash |
| Phase 8 Wi-Fi & Provisioning | `85,872 B` | `26.2%` | `1,059,305 B` | `70.3%` (of `1,472 KiB`) | `+28,084 B` RAM / `+569,584 B` Flash |
| Phase 9 REST API & WebSocket | `115,600 B` | `35.3%` | `1,125,029 B` | `74.6%` (of `1,472 KiB`) | `+29,728 B` RAM / `+65,724 B` Flash |
| **Phase 10 Auth, RBAC & TLS** | **`118,884 B`** | **`36.3%`** | **`1,274,341 B`** | **`84.5%`** (of `1,472 KiB`) | **`+3,284 B` RAM / `+149,312 B` Flash** |

### Phase 9 & Phase 10 Resource Impact Analysis
- **Static `.dram0.bss` Optimization**: Moving `Esp32HttpServerTransport`'s `reqBodyBuf_` / `respBodyBuf_` / `staticChunkBuf_` / `tlsCertPem_` / `tlsKeyPem_` (`10.7 KiB`) and `CredentialStore`'s `1.4 KiB` serialization scratch to lifecycle-owned heap allocations kept static DRAM at **`36.3%` (`118,884 B`)**, leaving **`208,796 B` (`~203.9 KiB`)** free for FreeRTOS task stacks (`24 KiB` across 6 app tasks), `esp_https_server` (`8 KiB` stack + `<= 2` TLS sockets × `~40 KiB` peak), and Wi-Fi/lwIP dynamic buffers.
- **Why Phase 10 Flash Increased by `+149.3 KiB`**: Linking ESP-IDF's native `esp_https_server` (mbedTLS TLS server handshake, X.509/ASN.1, ECDHE/AES-GCM) plus `mbedtls_pkcs5_pbkdf2_hmac` accounts for the majority of the `+149.3 KiB` delta. Remaining free Flash in `app0`: **`232,987 B` (`~227.5 KiB`)**.
- **Phase 15 BLE Headroom Note**: With `~227.5 KiB` remaining in `app0`, Phase 15 BLE MUST use lightweight NimBLE (or an explicit partition/feature review) rather than Bluedroid.
- **Zero New External Libraries**: Built strictly on ESP-IDF `4.4.7` / Arduino-ESP32 `2.0.17` built-in components (`esp_http_server`, `esp_https_server`, `mbedtls`, `esp_system`).

---

## 2. Single-Core (Phase 6) vs. Dual-Core 5-Task (Phase 8) Comparison

| Characteristic | Phase 6 Single-Core `loop()` (Core 1) | Phase 8 5-Task Dual-Core (Core 1 + Core 0) |
|---|---|---|
| ST7567 `100 kHz` I2C Display Transfer (~`85–100 ms` on HW) | Blocks safety & sensor polling on Core 1 | Isolated to Core 0 `DisplayUiTask` (Prio `1`, `200 ms`) |
| Historical Pagination & Model Updates | Not present | Isolated to Core 0 `PredictionTask` (Prio `2`, `<= 8` rec/step) |
| LittleFS Batch Flushes & Model Checkpoints | Executed inline in `loop()` on Core 1 | Isolated to Core 0 `StorageTask` (Prio `2`, `250 ms`) |
| Wi-Fi Scan / Reconnect / Captive Portal / DNS / mDNS / NTP | Not present | Isolated to Core 0 `NetworkTask` (Prio `2`, `100 ms` + notify) |
| Control & Safety Loop Period | `delay(5)` + variable jitter | `25 ms` deterministic `vTaskDelayUntil` on Core 1 (Prio `4`, TWDT) |
| Emergency Shutdown Path | Direct callback | Direct callback on Core 1 — **ZERO** mutexes, **ZERO** queues, **ZERO** flash/I2C/network I/O |

---

## 3. Host-Simulated Chronological Walk-Forward Prediction Accuracy (`PredictiveSimulator`)

> [!NOTE]
> **Honest Verification Scope**: The metrics below were measured on deterministic synthetic datasets in `test_estimation_and_evaluation` (`[env:native]`). Real-world tank accuracy, physical dual-core microsecond control jitter, and live 2.4 GHz Wi-Fi RF/heap behavior **have NOT been measured on physical hardware yet** and remain required in Phase 18.

| Simulated Scenario (`PredictiveSimulator`, Walk-Forward) | Sensor | Cycles | Model Ready | Duration Norm. MAE | Interval Coverage | Learned Rate / Outcome |
|---|---|---:|---|---:|---:|---|
| `NORMAL_PRESSURE_CYCLES` (`600 s ± 18 s`, `60 L/min`, `90 L/h`) | `PRESSURE_HX710` | `14` | **Yes** | `< 10%` | `>= 75%` | `~60.0 L/min` fill, `~90.0 L/h` depl |
| `NORMAL_FLOAT_CYCLES` (`420 s ± 18 s`, `7200 s` depl) | `FLOAT_SWITCH` | `12` | **Yes** | `< 10%` | Verified | Timing-only (`estimatedLevelAvailable = false`, zero fabricated `%`) |
| `NORMAL_REED_CYCLES` (discrete step intervals) | `RESISTIVE_REED` | `12` | **Yes** | Verified | Verified | Interval-bounded `~60 L/min` |
| `PUMP_DEGRADATION` (`60 -> 35 L/min` progressive drop) | `PRESSURE_HX710` | `12` | Degraded | — | — | **`anomalyFlagged = true`** (rate decline + duration rise) |
| `OUTLIER_SESSIONS` (single `2400 s` spike among `600 s`) | `PRESSURE_HX710` | `7` | **Yes** | Unaffected | — | Outlier rejected (`outlierCount = 1`) |
| `MODEL_DRIFT_SHIFT` (3 consecutive `950 s` shifts) | `PRESSURE_HX710` | `9` | `DEGRADED` | — | — | **`driftDetected = true`**, adapts cleanly |

---

## 4. Pending Physical Hardware Measurements (Phase 18)

The following measurements require an actual ESP32-WROOM-32 DevKit V1 + ST7567 + sensors + Wi-Fi router + phone on the bench and are explicitly marked **pending**:
- On-target `ControlSafetyTask` microsecond execution time & `vTaskDelayUntil` jitter under simultaneous `100 kHz` I2C display traffic + active Wi-Fi `AP_STATION` provisioning + scanning.
- Actual runtime `ESP.getFreeHeap()` / `ESP.getMinFreeHeap()` and `uxTaskGetStackHighWaterMark()` across all 5 tasks with Wi-Fi STA/AP + `esp_http_server` + `DNSServer` + `ESPmDNS` active.
- Real 2.4 GHz RF association, phone captive-portal auto-popup behavior across iOS/Android/macOS/Windows, real mDNS `.local` resolution, and real NTP round-trip latency.
- Measured dual-core SPI flash-cache stall duration during LittleFS `datafs` batch flushes & NVS `tv_net` commits.
- Hardware oscilloscope measurement of `CHORD_SW1_SW2` / critical-fault to `GPIO25` relay-OFF latency.
- On-chip ESP32-WROOM-32 wall-clock latency of `50,000` PBKDF2-HMAC-SHA256 iterations with `CONFIG_MBEDTLS_HARDWARE_SHA = 1` on Core 0 `AuthWorker` and concurrent Core 1 control jitter.
- Live `esp_https_server` TLS handshake latency and peak FreeRTOS heap watermark with `2` concurrent HTTPS + WSS clients.


---

## Phase 11 Addendum — Embedded Web Dashboard Asset & Firmware Delta Benchmarks

- **Production Dashboard Bundle (`node scripts/build_dashboard.mjs`, `VITE_MOCK_MODE=false`)**:
  - Total Uncompressed (`dashboard/dist/`): **`157,314 B` (`153.63 KiB`)** across `index.html`, `theme-init.js`, `index-*.css`, `index-*.js`, plus `asset-manifest.json`.
  - Total Staged Level-9 Gzip (`data/www/`): **`45,104 B` (`44.05 KiB`)** = **`9.83%`** of the `448.00 KiB` (`458,752 B`) isolated `webui` LittleFS partition (well within both the `320 KiB` hard cap and `150 KiB` provisional Phase 11 target).
  - Production Audits: **0** external CDN/font URLs, **0** emitted mock/dev chunks, **0** dev credentials or markers.
- **ESP32 Firmware Impact (Phase 11 Strict CSP + Security Headers in `Esp32HttpServerTransport.cpp`)**:
  - Static RAM (`.dram0.data` `24,956 B` + `.dram0.bss` `93,928 B`): **`118,884 / 327,680 B` (`36.3%`)** — **`+0 B` delta** vs Phase 10.
  - Flash (`firmware.bin` `1,281,248 B` vs Phase 10 `1,280,912 B`): **`+336 B` delta** (`~84.6%` of `1,472 KiB` `app0`, `~227.2 KiB` free).
- **Host Automated Test Performance (`dashboard/`)**:
  - `tsc --noEmit`: `0` errors (`strict: true`)
  - `eslint src tests`: `0` errors, `0` warnings
  - `vitest run`: `5/5` test files, `27/27` tests PASS in `1.07 s`
- **Pending Phase 18 Physical Hardware Benchmarks**: Live browser-to-ESP32 Wi-Fi gzip transfer latency, concurrent HTTPS + WSS heap watermarks, and physical oscilloscope Core 1 shutdown latency under active dashboard streaming.


---

## Phase 12 Addendum — Animated Tank Visualization & Real-Time Monitoring Benchmarks

- **Production Dashboard Bundle (`node scripts/build_dashboard.mjs`, `VITE_MOCK_MODE=false`)**:
  - Total Uncompressed (`dashboard/dist/` + manifest): **`202,249 B` (`197.51 KiB`)** (`+43.88 KiB` vs Phase 11).
  - Total Staged Level-9 Gzip (`data/www/`): **`57,124 B` (`55.79 KiB`)** (**`+11.74 KiB` incremental** vs Phase 11) = **`12.45%`** of the `448.00 KiB` isolated `webui` LittleFS partition (`264.21 KiB` headroom remaining inside the `320 KiB` hard cap for Phase 13).
  - Production Audits: **0** external CDN/font URLs, **0** emitted mock chunks, **0** dev secrets/markers.
- **ESP32 Firmware Impact (`DEC-P12-01` Read-Only Tank Geometry & Sensor Metadata in `ApiRouter.cpp`)**:
  - Static RAM (`.dram0.data` `24,956 B` + `.dram0.bss` `93,928 B`): **`118,884 / 327,680 B` (`36.3%`)** — **`+0 B` delta** vs Phase 11.
  - Flash (`firmware.bin` `1,282,144 B` vs Phase 11 `1,281,248 B`): **`+896 B` delta** (`~84.6%` of `1,472 KiB` `app0`, `~226.3 KiB` free).
- **Host Automated Test Performance**:
  - `tsc --noEmit`: `0` errors (`strict: true`)
  - `eslint src tests`: `0` errors, `0` warnings
  - `vitest run`: `8/8` test files, **`40/40` tests PASS** in `1.59 s`
- **Pending Phase 18 Physical Hardware Benchmarks**: Live multi-browser HTTPS + WSS heap watermarks, low-end Android 60 fps live compositor profiling, and physical oscilloscope Core 1 shutdown latency under active dashboard telemetry streaming.
