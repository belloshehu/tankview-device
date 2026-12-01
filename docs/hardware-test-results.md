# TankView 2.0 — Preliminary Physical Hardware Test Results

**Organization**: Sightek Nigeria Limited  
**Last Updated**: 2026-12-01  
**Physical Flashing Status**: **AUTHORIZED & EXECUTED (`esp32dev_hwtest` @ `0x20000` + `webui` @ `0x360000` on `/dev/cu.usbserial-0001`; `nvs` & `datafs` untouched)**

> [!IMPORTANT]
> **Honest Verification Separation**: This document strictly separates `[COMPILE-TIME]`, `[HOST UNIT TEST / SIMULATED]`, and `[PHYSICAL HARDWARE]` results. No physical ESP32 measurements are claimed prior to user-authorized flashing and bench execution.

---

## 1. Pre-Upload Automated Verification Baselines (`[COMPILE-TIME]` & `[HOST UNIT TEST]`)

| Verification Gate | Category | Result | Measured Value / Evidence |
|---|---|---|---|
| `pio run -e esp32dev` | `[COMPILE-TIME]` | **PASS** | `1,587,840 B` `.bin` (`93.19%` of `1,664 KiB` `app0`, `113.38 KiB` free); `121,072 B` static DRAM (`36.95%`) |
| `pio run -e esp32dev_hwtest` | `[COMPILE-TIME]` | **PASS** | `1,588,192 B` `.bin` (`93.21%` of `1,664 KiB` `app0`, `113.03 KiB` free); `121,080 B` static DRAM (`37.0%`) |
| `pio run -e esp32dev -t buildfs` | `[COMPILE-TIME]` | **PASS** | Clean `littlefs.bin` from `data/www/` |
| `pio test -e native` | `[HOST UNIT TEST]` | **PASS** | `52/52` suites, `181/181` tests (`0` failures) |
| Dashboard (`vitest`, `tsc`, `eslint`) | `[HOST UNIT TEST]` | **PASS** | `13/13` suites, `56/56` tests |
| `node scripts/build_dashboard.mjs` | `[COMPILE-TIME]` | **PASS** | `97.68 KiB` total / `93.00 KiB` assets (`50.9%` of `192 KiB` `webui`) |
| `mobile-ble-reference` Node tests | `[HOST UNIT TEST]` | **PASS** | `4/4` tests |
| `scripts/test_api_contract.sh` | `[STATIC AUDIT]` | **PASS** | `30` routes verified |
| `node scripts/resource_budget.mjs` | `[COMPILE-TIME]` | **PASS** | Within `95%` `app0` and `144 KiB` `webui` guardrails |

---

## 2. Physical Hardware Test Results (`[PHYSICAL HARDWARE]` — Pending Upload Authorization)

| # | Test Area | Result | Measured Key Metrics | Defects / Observations |
|---:|---|---|---|---|
| 1 | Standalone ESP32 startup | **PARTIAL / DEFECT FOUND** | `ESP32-D0WD-V3 rev3`, `240MHz/2c`, `Flash=4194304B`, `PSRAM=0B`, `FreeHeap=80804B`, `LargestBlock=77812B (4% frag)`, `webui=MOUNTED`, `RelayEnergized=NO`, all 30 fields printed | **`HW-DEF-01`**: `loopTask` TWDT abort at `10.52 s` (TWDT subscribed to `loopTask` in `setup()` instead of `ControlSafetyTask`). **`HW-DEF-02`**: `Network` task `HwmFree=140–156 B`. **`HW-DEF-03`**: `AppPart` metadata shows stale `1507328B` vs `1703936B`. |
| 2 | GPIO verification | `PENDING PHYSICAL HARDWARE` | `GPIO25 = ___ V` | — |
| 3 | GLCD initialization | `PENDING PHYSICAL HARDWARE` | `I2C addr = ___` | — |
| 4 | Pushbutton operation | `PENDING PHYSICAL HARDWARE` | — | — |
| 5 | LED operation | `PENDING PHYSICAL HARDWARE` | — | — |
| 6 | Buzzer operation | `PENDING PHYSICAL HARDWARE` | — | — |
| 7 | Float switch acquisition | `PENDING PHYSICAL HARDWARE` | — | — |
| 8 | Resistive reed sensor acquisition | `PENDING PHYSICAL HARDWARE` | — | — |
| 9 | Pressure sensor acquisition | `PENDING PHYSICAL HARDWARE` | — | — |
| 10 | Sensor selection & calibration | `PENDING PHYSICAL HARDWARE` | — | — |
| 11 | Simulated pump operation | `PENDING PHYSICAL HARDWARE` | `GPIO25 max = ___ V` | — |
| 12 | Safety & fault management | `PENDING PHYSICAL HARDWARE` | — | — |
| 13 | Persistent configuration | `PENDING PHYSICAL HARDWARE` | — | — |
| 14 | Wi-Fi provisioning | `PENDING PHYSICAL HARDWARE` | — | — |
| 15 | Web dashboard access | `PENDING PHYSICAL HARDWARE` | — | — |
| 16 | Authentication & RBAC | `PENDING PHYSICAL HARDWARE` | `PBKDF2 ms = ___` | — |
| 17 | WebSocket telemetry | `PENDING PHYSICAL HARDWARE` | — | — |
| 18 | BLE advertising & pairing | `PENDING PHYSICAL HARDWARE` | — | — |
| 19 | BLE telemetry | `PENDING PHYSICAL HARDWARE` | `MTU = ___` | — |
| 20 | Historical data recording | `PENDING PHYSICAL HARDWARE` | — | — |
| 21 | Predictive intelligence data collection | `PENDING PHYSICAL HARDWARE` | — | — |
| 22 | Predictive maintenance initialization | `PENDING PHYSICAL HARDWARE` | — | — |
| 23 | Multicore task execution | **FAIL (`HW-DEF-01`, `HW-DEF-02`)** | `ControlSafety` Core 1 `HwmFree=1628B`, `MaxUs=3.68–4.13ms`, `Missed=0`; `Network` Core 0 `HwmFree=140–156B` | `loopTask` TWDT reset at `10.52 s` + `Network` stack `< 512 B` headroom |
| 24 | Resource pressure handling | `PENDING PHYSICAL HARDWARE` | `MinHeap = ___ B` | — |
| 25 | Extended-duration stability (2–4 h) | `PENDING PHYSICAL HARDWARE` | `Duration = ___ h` | — |

---

## 3. Hardware Integration Defect Log

| Defect ID | Severity | Test # | Description | Status |
|---|---|---|---|---|
| `HW-PRE-01` | Info (Expected) | #1 / #20 | Blank ESP32 `datafs` (`0x390000`) reports `UNMOUNTED` because `formatOnFail=false` protects existing data | Confirmed on silicon |
| `HW-PRE-02` | Info (Expected) | #15 / #16 | Unprovisioned NVS `tv_tls` fails closed (`503 TRANSPORT_SECURITY_REQUIRED`) on authenticated REST routes | Confirmed on silicon |
| `HW-DEF-01` | **CRITICAL** | #1 / #23 | `E (10520) task_wdt: loopTask (CPU 1)` abort at `10.52 s` because `gWatchdog.init()` in `setup()` subscribes `loopTask` instead of `ControlSafetyTask` when multicore starts | **OPEN — Fix required before further bench tests** |
| `HW-DEF-02` | **HIGH** | #1 / #23 | Core 0 `Network` task (`4,096 B` stack) drops to `140–156 B` free stack headroom during Wi-Fi Provisioning AP + BLE advertising (below `512 B` minimum safe gate) | **OPEN — Increase `TASK_NETWORK_STACK_BYTES` to `6144 B`** |
| `HW-DEF-03` | **LOW** | #1 | `ResourceManager` reports stale `AppPart=1507328B` (`1,472 KiB`) instead of approved `DEC-P15-01 Option A` `1,703,936 B` (`1,664 KiB`) | **OPEN — Update `appPartitionBytes` constant** |
