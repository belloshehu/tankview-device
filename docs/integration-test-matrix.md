# TankView 2.0 — Phase 14 End-to-End Integration Test Matrix

All automated verification commands executed after the final Phase 14 code changes (`src/main.cpp` fix included).

## 1. Automated Verification Results (`[MEASURED / VERIFIED]`)

| Verification Layer | Command / Suite | Scope | Result | Evidence Type |
|---|---|---|---|---|
| **ESP32 Firmware Build** | `pio run -e esp32dev -s` | Full Phases 1–14 firmware (`app0`: `1,300,160 B` / `86.26%`, static DRAM: `103,620 B` / `31.62%`) | **PASS** (exit `0`) | Compiled target ELF/BIN |
| **LittleFS WebUI Build** | `pio run -t buildfs -e esp32dev -s` | Staged gzipped `data/www/` LittleFS image (no flashing executed) | **PASS** (exit `0`) | LittleFS image build |
| **Native Firmware Regression** | `pio test -e native` | All `47/47` Unity suites (`165/165` test cases) incl. `test_phase14_integration_and_resources` | **PASS** (`165/165`, `00:02:08.447`) | Host native unit + simulated soak |
| **Phase 14 Integration & Soak** | `test_phase14_integration_and_resources` | Pressure escalation/hysteresis, `503 RESOURCE_RESTRICTED` export shedding, `501 PROFILE_UNAVAILABLE`, accelerated 24h (`1,440`-min) soak | **PASS** (`3/3`) | Host native simulation |
| **Dashboard TypeCheck** | `cd dashboard && npx tsc --noEmit` | Strict TypeScript (`strict: true`, zero `any` escapes) | **PASS** (exit `0`) | Static type check |
| **Dashboard Lint** | `cd dashboard && npm run lint` | ESLint rules across Preact/TS codebase | **PASS** (exit `0`) | Static analysis |
| **Dashboard Unit & UI Tests** | `cd dashboard && npm run test` | `12/12` Vitest suites (`54/54` tests) incl. `diagnostics-and-resources.test.tsx` | **PASS** (`54/54`, `2.49 s`) | Simulated DOM (happy-dom) |
| **Dashboard Asset Pack & Gate** | `node scripts/build_dashboard.mjs` | Gzip level-9 bundle (`88,437 B` assets / `92,977 B` total = `19.28%` / `20.27%` of `448 KiB`), max path `<= 24` chars, 0 CDNs, 0 mock leaks | **PASS** (exit `0`) | Build + budget gate |
| **API Contract Check** | `bash scripts/test_api_contract.sh` | OpenAPI 3.1 + router parity across `30` verified REST routes | **PASS** (exit `0`) | Contract verification |
| **Resource Budget Calculator** | `node scripts/resource_budget.mjs` | ELF sections + `partitions/tankview_4mb.csv` + `asset-manifest.json` + retention + Phase 15–20 projections | **PASS** (exit `0`) | Reproducible audit JSON |

## 2. Physical Hardware Verification Matrix (`[PENDING PHYSICAL HARDWARE — PHASE 18 / POST-APPROVAL]`)

| Test ID | Target Verification | Status |
|---|---|---|
| `HW-P14-01` | On-device runtime `freeHeapBytes`, `minimumFreeHeapBytes`, `largestFreeBlockBytes` under Wi-Fi AP/STA + 4 WebSocket clients | **Pending user-approved flash** |
| `HW-P14-02` | Per-task FreeRTOS stack high-water marks (`uxTaskGetStackHighWaterMark`) across all 6 tasks + HTTP server | **Pending user-approved flash** |
| `HW-P14-03` | Live 24-hour physical ESP32 soak test with continuous STA/WS load and `0` WDT resets | **Pending user-approved flash** |
| `HW-P14-04` | Real-time Core 1 safety shutdown & oscilloscope timing verification (`GPIO25` relay physically tested in Phase 18) | **Pending Phase 18** |
