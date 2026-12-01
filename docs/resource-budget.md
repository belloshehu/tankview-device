# TankView 2.0 — ESP32 Resource Budget (4 MiB Flash, 0 B PSRAM)

Generated and cross-checked against `node scripts/resource_budget.mjs` on the Phase 16 `esp32dev` build.

## 1. Confirmed Hardware Envelope

- **Physical Flash**: `4,194,304 B` (`4,096 KiB` / `4 MiB`) `[PHYSICALLY CONFIRMED]`
- **Usable Static DRAM**: `327,680 B` (`320 KiB`) `[ARCHITECTURE]`
- **PSRAM**: `0 B` (Free PSRAM = `0 B`) `[PHYSICALLY CONFIRMED]`
- **Diagnostic-Sketch Free Heap**: `333,804 B` (~`326 KiB`) — **not** full-firmware runtime heap!

## 2. Measured Current Utilization (Phases 1–16, `DEC-P15-01 Option A`)

| Subsystem / Region | Budget / Limit | Measured Usage | Remaining | Status |
|---|---:|---:|---:|---|
| Application Flash (`app0` / `app1` OTA) | `1,703,936 B` (`1,664 KiB`) | `1,584,960 B` (`1,547.81 KiB`, `93.02%`) | **`118,976 B` (`116.19 KiB`)** | **PASS (Phases 1–16 incl. NimBLE 1.4.3 + Predictive Maintenance)** |
| Static DRAM (`.dram0.data + .bss`) | `327,680 B` (`320 KiB`) | `121,072 B` (`118.23 KiB`, `36.95%`) | `206,608 B` (`201.77 KiB`) | **PASS** (`-2,928 B` net vs Phase 15 via BLE buffer compaction) |
| App FreeRTOS Task Stacks (6 + HTTP) | `327,680 B` | `30,720 B` (`30.00 KiB`) | — | **PASS** (zero new app tasks; diagnostics inside Core 0 `PredictionTask`) |
| Framework Stacks (Wi-Fi/lwIP/NimBLE) | `327,680 B` | `~28,672 B` (`~28 KiB`) `[ESTIMATED]` | `~147,216 B` pre-radio `[ESTIMATED]` | `[PENDING PHYSICAL HARDWARE]` |
| WebUI LittleFS Assets (`webui`) | `196,608 B` (`192 KiB`) | `95,233 B` assets / `100,027 B` total (`48.44%` / `50.88%`) | `~94.3 KiB` | **PASS** (within `144 KiB` hard cap) |
| Historical LittleFS (`datafs`) | `393,216 B` (`384 KiB`) | `229,376 B` history usable (`75%` cap minus `64 KiB` meta) | `68 d` Float / `11 d` Reed / `5 d` HX710B | **PASS** |

## 3. Future Phase Resource Projections (Phases 17–20 — `[ESTIMATED]`)

| Future Phase | Estimated Flash Delta | Estimated Peak DRAM Delta | Fit on Current `app0` (`116.19 KiB` free) | Mitigation Strategy |
|---|---|---|---|---|
| **Phase 15 (NimBLE 1.4.3 BLE + GATT)** | **`+259.56 KiB` `[MEASURED]`** | **`+19.90 KiB` static `[MEASURED]`** (compacted `-5.53 KiB` in Phase 16) | **IMPLEMENTED** | Dual-OTA `1,664 KiB` slots preserved |
| **Phase 16 (Predictive Maintenance)** | **`+18.56 KiB` `[MEASURED]`** | **`+2.66 KiB` module / `-2.86 KiB` net `[MEASURED]`** | **IMPLEMENTED (`93.02%` of `1,664 KiB` `app0`)** | Runs inside existing Core 0 `PredictionTask`, zero new tasks |
| **Phase 17 (Security Hardening + OTA)** | `35–60 KiB` | `16–32 KiB` (transient TLS/OTA) | **Fits** (`app0`/`app1` `1,664 KiB` dual OTA ready) | Pause BLE/WS during OTA |
| **Phase 18 (Hardware Validation)** | `0–10 KiB` | `0–2 KiB` | **Fits comfortably** | Conditional bench instrumentation |
| **Phase 19 (Firebase REST Client)** | `45–85 KiB` | `28–48 KiB` (outbound TLS) | **Tight with concurrent BLE** | Compile-time profile (`ENABLE_BLE=0` vs `ENABLE_FIREBASE=1`) or mutually exclusive operating profiles |
| **Phase 20 (Release & QA)** | `0 KiB` (net trim) | `0 KiB` | Fits | Final dead-code & symbol pruning |
