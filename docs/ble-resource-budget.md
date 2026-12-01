# TankView 2.0 — BLE Resource Budget & Phase 14 Comparison (Phase 15)

All compile-time and ELF/BIN metrics below are **`[MEASURED]`** via `node scripts/resource_budget.mjs` and `xtensa-esp32-elf-nm` on `.pio/build/esp32dev/firmware.elf` (`h2zero/NimBLE-Arduino @ 1.4.3`, Peripheral-only, max 1 connection, max 4 bonds, Classic BT released, logs disabled, Core 0 pinned).

## 1. Exact Measured Delta: Phase 14 (BLE Off) vs. Phase 15 (Full NimBLE BLE)

| Resource Metric | Phase 14 Baseline | Phase 15 (NimBLE 1.4.3) | Exact Measured Delta | Utilization / Headroom | Evidence |
|---|---:|---:|---:|---|---|
| `app0` / `app1` Partition Size | `1,507,328 B` (`1,472 KiB`) | **`1,703,936 B` (`1,664 KiB`)** | `+196,608 B` (`DEC-P15-01 A`) | Dual-slot OTA preserved | `[MEASURED — CSV]` |
| **`firmware.bin` Size** | `1,300,160 B` (`1,269.69 KiB`) | **`1,565,952 B` (`1,529.25 KiB`)** | **`+265,792 B` (`+259.56 KiB`)** | **`91.90%` (`137,984 B` / `134.75 KiB` free)** | `[MEASURED — BIN]` |
| **Static DRAM (`.dram0.data + .bss`)** | `103,620 B` (`31.62%`) | **`124,000 B` (`37.84%`)** | **`+20,380 B` (`+19.90 KiB`)** | `gBleManager = 10,912 B` + NimBLE BSS `~9.5 KiB` | `[MEASURED — ELF]` |
| Application FreeRTOS Task Stacks | `30,720 B` (6 app tasks + HTTP) | **`30,720 B` (zero new app tasks)** | **`0 B`** | NimBLE host task (`4 KiB`) runs on Core 0 | `[MEASURED — CONFIG]` |
| Estimated Pre-Wi-Fi/BLE Free DRAM | `~164,668 B` | **`~144,288 B`** (`~140.9 KiB`) | `-20,380 B` | Live Wi-Fi + BLE heap pending bench | `[ESTIMATED]` |
| `webui` Partition & Staged Assets | `448 KiB` (`90.80 KiB` used) | **`192 KiB` (`91.16 KiB` total / `86.73 KiB` assets)** | Reclaimed `256 KiB` | **`47.5%` (`45.17%` assets)** — `100.8 KiB` free | `[MEASURED — BUILD]` |
| `datafs` Partition & Retention | `512 KiB` (`97`/`16`/`8` d) | **`384 KiB` (`229,376 B` history)** | Reclaimed `128 KiB` | **`68 d` Float / `11 d` Reed / `5 d` HX710B** | `[ESTIMATED]` |

## 2. Largest Static BLE DRAM Symbols

- `gBleManager` (`10,912 B`): Contains fixed zero-heap `BleReassembler` (`~1.05 KiB`), 8-slot priority outbound queue (`~8.5 KiB`), 4-slot inbound queue (`~1.0 KiB`), and `BleSecurityManager` 4-bond metadata table (`~0.35 KiB`).
- NimBLE host & controller static BSS: `~9,468 B` (`~9.25 KiB`) after disabling Central/Observer roles, capping `MAX_CONNECTIONS=1`, and releasing Classic BT controller memory on boot.

## 3. Compile-Time Exclusion Verification

Overriding `-DENABLE_BLE=0` in `platformio.ini` cleanly excludes `NimBleTransport` and BLE runtime initialization, returning the firmware to the Phase 14 `LOCAL_WEB` footprint.
