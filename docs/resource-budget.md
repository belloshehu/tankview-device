# TankView 2.0 — ESP32 Resource Budget (4 MiB Flash, 0 B PSRAM)

Generated and cross-checked against `node scripts/resource_budget.mjs` and PlatformIO builds on the Phase 17 `esp32dev` and `esp32dev_prod` firmware (`2.0.0-p17`).

## 1. Confirmed Hardware Envelope

- **Physical Flash**: `4,194,304 B` (`4,096 KiB` / `4 MiB`) `[PHYSICALLY CONFIRMED]`
- **Usable Static DRAM**: `327,680 B` (`320 KiB`) `[ARCHITECTURE]`
- **PSRAM**: `0 B` (Free PSRAM = `0 B`) `[PHYSICALLY CONFIRMED]`
- **Measured Live `LOCAL_WEB` Free Internal Heap (`TV-035DEC`, 2026-12-05)**: `31,452 B` (`min 28,484 B`, largest contiguous block `29,684 B`) `[PHYSICALLY CONFIRMED — PRE-PHASE-17]`

## 2. Measured Current Utilization (Phases 1–17, `DEC-P15-01 Option A` — Unchanged Partition Table)

| Subsystem / Region | Budget / Limit | Measured Usage (`esp32dev` / `esp32dev_prod`) | Remaining | Status |
|---|---:|---:|---:|---|
| Application Flash (`app0` / `app1` OTA `.bin`) | `1,703,936 B` (`1,664 KiB`) | `1,627,904 B` (`95.54%`) / **`1,626,080 B` (`95.43%`)** | **`76,032 B` (`74.25 KiB`)** / **`77,856 B` (`76.03 KiB`)** | **FITS DUAL OTA** (note: `0.43%–0.54%` above `95%` soft warning threshold in `resource_budget.mjs`) |
| Application Flash (ELF program size) | `1,703,936 B` (`1,664 KiB`) | `1,621,321 B` (`95.2%`) / **`1,619,505 B` (`95.0%`)** | `82,615 B` / `84,431 B` | **PASS** (`+32.9 KiB` / `+31.1 KiB` net ELF delta vs pre-Phase-17 `1,588,429 B`) |
| Static DRAM (`.dram0.data + .bss`) | `327,680 B` (`320 KiB`) | `123,896 B` (`37.81%`) / **`123,888 B` (`37.81%`)** | `203,784 B` / `203,792 B` | **PASS** (`+2,704 B` / `+2.64 KiB` net vs pre-Phase-17 `121,192 B`) |
| App FreeRTOS Task Stacks (6 + HTTP) | `327,680 B` | `32,768 B` (`32.00 KiB`) | — | **PASS** (zero new FreeRTOS tasks in Phase 17) |
| Framework Stacks (Wi-Fi/lwIP/NimBLE) | `327,680 B` | `~28,672 B` (`~28 KiB`) `[ESTIMATED]` | `~142,344 B` pre-radio `[ESTIMATED]` | `[PENDING PHASE 18 PHYSICAL BENCH]` |
| WebUI LittleFS Assets (`webui`) | `196,608 B` (`192 KiB`) | `104,113 B` (`52.95%`) assets / `109,407 B` (`106.84 KiB`, `55.6%`) total | `~85.16 KiB` | **PASS** (well within `144 KiB` hard cap; lazy `FirmwareSystemPage` = `3.96 KiB` gz) |
| Historical LittleFS (`datafs`) | `393,216 B` (`384 KiB`) | `229,376 B` history usable (`75%` cap minus `64 KiB` meta) | `68 d` Float / `11 d` Reed / `5 d` HX710B | **PASS** (`formatOnFail=false`, preserved across OTA) |

## 3. Phase Resource History & Future Projections (Phases 15–20)

| Phase | Flash Delta | Peak / Static DRAM Delta | Fit on Current `app0` (`1,664 KiB`) | Mitigation / Notes |
|---|---|---|---|---|
| **Phase 15 (NimBLE 1.4.3 BLE + GATT)** | **`+259.56 KiB` `[MEASURED]`** | **`+19.90 KiB` static `[MEASURED]`** | **IMPLEMENTED** | Dual-OTA `1,664 KiB` slots preserved (`DEC-P15-01 Option A`) |
| **Phase 16 (Predictive Maintenance)** | **`+18.56 KiB` `[MEASURED]`** | **`+2.66 KiB` module / `-2.86 KiB` net `[MEASURED]`** | **IMPLEMENTED** | Runs inside existing Core 0 `PredictionTask`, zero new tasks |
| **Phase 17 (Security Hardening + Signed Dual-Slot OTA)** | **`+32.9 KiB` ELF / `+34.6 KiB` `.bin` (`esp32dev_prod` `+31.1 KiB` ELF) `[MEASURED]`** | **`+2.64 KiB` static DRAM `[MEASURED]`** + `2 KiB` streaming OTA chunk (reuses `staticChunkBuf_`) | **IMPLEMENTED (`95.43%` prod / `76.03 KiB` free)** | Zero new tasks; pauses BLE & non-admin WS during OTA; reuses existing mbedTLS ECDSA/SHA-256 |
| **Phase 18 (Comprehensive Hardware Validation)** | `0–8 KiB` `[ESTIMATED]` | `0–2 KiB` `[ESTIMATED]` | **Fits comfortably** | Uses `esp32dev_hwtest` conditional instrumentation (`-DTANKVIEW_HWTEST_DIAG=1`) |
| **Phase 19 (Firebase REST Client)** | `45–85 KiB` `[ESTIMATED]` | `28–48 KiB` (outbound TLS) `[ESTIMATED]` | **TIGHT (`76.03 KiB` remaining in `app0`)** | **Mandatory architectural gate**: requires compile-time profile separation (`ENABLE_BLE=0` vs `ENABLE_FIREBASE=1`), dead-symbol pruning, or approved flash/partition revision |
| **Phase 20 (Release & QA)** | `0 KiB` (net trim) `[ESTIMATED]` | `0 KiB` `[ESTIMATED]` | Fits | Final dead-code, demo screen (`Phase2DemoScreen`/`Phase3SensorDemoScreen`), and symbol pruning |
