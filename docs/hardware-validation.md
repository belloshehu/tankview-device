# TankView 2.0 — Phase 18 Hardware Validation & 72-Hour Reliability Test Specification

**Organization**: Sightek Nigeria Limited  
**Target Hardware**: Fabricated TankView V2 PCB + ESP32-WROOM-32 (`ESP32-D0WD-V3 rev 3.1`, `4 MiB` Flash, `0 B` PSRAM)

> [!CAUTION]
> **Electrical & Safety Rules**:
> 1. Never energize a mains-powered pump during initial bench testing. Verify `GPIO25` relay control using a low-voltage isolated LED indicator or multimeter only.
> 2. Never claim independent overflow, dry-run, or motor electrical protection unless the physical hardware sensing circuit is installed and verified end-to-end.
> 3. Never flash hardware, erase NVS, format LittleFS, or write eFuses without explicit authorization.

---

## 1. 23-Point Physical Hardware Validation Matrix

| ID | Validation Test | Required Hardware / Setup | Pass Criteria |
|---|---|---|---|
| `HW-01` | Cold boot & fail-safe startup | USB/DC power cycle (`COM3`) | `GPIO25` stays LOW (`0 V`) throughout boot; `ResetReason=POWER_ON`; `RelayEnergized=NO`; `0` `bootloader_mmap` errors; all 5 app tasks running with `Missed=0` |
| `HW-02` | Power interruption & restoration | Hard power cut during idle & config write | Clean reboot; NVS config & Wi-Fi creds intact; no corrupted config; pump remains OFF |
| `HW-03` | Float switch operation | Physical float switch on `GPIO36` | Accurate LOW/HIGH transitions; debounced level state; never fabricates intermediate `%` |
| `HW-04` | Resistive multi-step reed sensor | Physical reed ladder on `ADC1` (`GPIO39`) | Monotonic ADC steps across water levels; stable filtered reading |
| `HW-05` | HX710B pressure sensor | Physical HX710B on `GPIO34`/`GPIO23` | Valid 24-bit differential counts; zero SPI/Wi-Fi conflict |
| `HW-06` | Sensor disconnection / open-circuit | Disconnect active sensor lead | `SensorManager` detects `UNSTABLE`/`FAULTY` (`CHATTERING`/open); `pump=OFF`; fault raised |
| `HW-07` | Sensor selection & safe swap | GLCD or HTTPS `PUT /api/v1/sensors/selection` | Pump halted before swap; selection persists across reboot |
| `HW-08` | Sensor calibration persistence | Guided Float/Reed/HX710B calibration | Calibration revision increments; survives power cycle |
| `HW-09` | ST7567 GLCD contrast & readability | ST7567 128×64 I2C (`0x3F`, `GPIO21`/`22`) | Crisp text/icons at preserved contrast `200U` + U8g2 default regulator ratio; zero flicker |
| `HW-10` | Two-button navigation (`SW1`/`SW2`) | Physical `GPIO26`/`GPIO27` | Clean debounce, short/long press navigation across all menus + `CHORD_SW1_SW2` emergency stop |
| `HW-11` | LED indicators & buzzer | On-board LEDs & piezo buzzer | Normal status, alert cadence, and mute behavior verified |
| `HW-12` | Pump command handling (safe low-V) | Low-voltage test load / multimeter on `GPIO25` | Authorized start/stop/mode routed through `CommandGateway` -> `PumpController` -> `SafetyManager` |
| `HW-13` | Safety lockout & persistence | Trigger critical fault / E-Stop + power cycle | Pump de-energizes immediately; lockout persists in NVS (`tv_saf`) across reboot until authorized reset |
| `HW-14` | Maximum runtime enforcement | Configure short bench max-runtime limit (low-V) | Deterministic shutdown at limit; lockout latched |
| `HW-15` | Wi-Fi provisioning (GLCD + CaptivePortal) | GLCD `Start provision` + smartphone | WPA2 AP starts with unique passphrase; smartphone provisions STA without typing password on 2 buttons |
| `HW-16` | Wi-Fi automatic reconnection | Power-cycle router / AP off-on | Reconnects automatically within backoff window; `WebServerManager` recovers cleanly |
| `HW-17` | Direct hotspot connectivity | Smartphone connected directly to TankView AP (`192.168.4.1`) | Local dashboard & API accessible with zero internet |
| `HW-18` | External 4G MiFi connectivity | Connect to portable MiFi (`MTN_4G_854DDB`) | Stable STA DHCP lease, low loss, local LAN control verified |
| `HW-19` | BLE connectivity (`prod_connected`) | Boot `MOBILE` profile + smartphone BLE scanner | Advertises `TankView-<ID>`, LESC 6-digit passkey on GLCD, single-client session auth & telemetry |
| `HW-20` | Wi-Fi & BLE mode switching | Switch `LOCAL_WEB` <-> `MOBILE` (persisted `tv_prof/boot_mode`) | Clean reboot transition; `LOCAL_WEB` reclaims `ESP_BT_MODE_BTDM`; Core 1 safety uninterrupted |
| `HW-21` | Embedded HTTPS dashboard access | Browser / curl to `https://<ip>:443` | TLS 1.2 handshake PASS, HSTS + CSP headers, `PROD_LITE` assets `200 OK`, unauth routes `401` |
| `HW-22` | Mobile communication contract | REST/WS + BLE client probe | Consistent JSON/binary schemas, `CommandGateway` enforcement, `501` on stripped routes |
| `HW-23` | Signed dual-slot OTA & rollback | HTTPS `begin` + `2 KiB` streaming `upload` -> `app1` -> reboot -> `rollback` | Tampered/downgrade rejected; valid signed image boots `app1`, confirms via `BootValidationManager`, rolls back cleanly to `app0` |

## 2. 72-Hour Continuous Reliability & Stress Test Protocol (Section 16)

Execute unattended using [scripts/hw_soak_logger.py](file:///c:/Users/user/Desktop/projects/tankview-device/scripts/hw_soak_logger.py):

```powershell
& 'C:\Users\user\.platformio\penv\Scripts\python.exe' scripts/hw_soak_logger.py --port COM3 --duration-hours 72 --url https://192.168.0.2 --out soak_72h.csv
```

### Mandatory Recorded Metrics & Acceptance Thresholds
- **Minimum Free Heap (`min_heap_b`)**: `>= 6,000 B` under active HTTPS TLS 1.2; `>= 45,000 B` idle (`prod_connected` `LOCAL_WEB`) / `>= 65,000 B` idle (`prod_wifi`), with **zero downward heap drift** over 72 hours.
- **Largest Contiguous Free Block (`largest_block_b`)**: `>= 40,000 B` idle (`Frag <= 15%`), `>= 12,000 B` during active TLS 1.2.
- **Task Stack High-Water Marks (`min_stack_b`)**: `>= 512 B` across all 5 active FreeRTOS tasks (`ControlSafety`, `StoragePrediction`, `DisplayUI`, `Network`, `AuthWorker`).
- **Unexpected Resets (`unexpected_resets`)**: **`0`**.
- **Watchdog Events (`wdt_events`)**: **`0`**.
- **Memory Allocation Failures (`alloc_failures`)**: **`0`**.
- **Control Loop Timing (`ControlSafety MaxUs`)**: `< 10,000 µs` (`25 ms` period, **`0` missed deadlines**).
- **Software Shutdown Response Time**: `< 100 ms` from fault / `CHORD_SW1_SW2` trigger to `GPIO25` LOW.
- **Network Reconnection**: 100% recovery across scheduled router power-cycles during the 72-hour window.

---

## 3. Physical Silicon Flash & Bring-Up Verification (`esp32dev_prod_wifi`, `TV-035DEC`, `COM3`)

**Date**: 2026-12-08 | **Chip**: `ESP32-D0WD-V3 rev 3.1` | **MAC**: `70:4b:ca:03:5d:ec` | **Firmware**: `v2.0.0-p18` (`esp32dev_prod_wifi`, `1,336,160 B`, `78.42%` of `app0`)

### Physical Defects Discovered & Resolved During Flash Bring-Up
| Defect ID | Symptom on Silicon | Root Cause | Resolution & Verification |
|---|---|---|---|
| **`HW-DEF-06`** | Bootloader `rst:0x3 (SW_RESET)` bootloop + `uploadfs` wrote `webui` to `datafs` (`0x390000`) | PlatformIO's built-in Arduino-ESP32 `upload` hardcodes `boot_app0.bin` @ `0x0E000` (inside `nvs`) and `firmware.bin` @ `0x10000` (instead of `app0` @ `0x20000`), and `uploadfs` targets the last `spiffs` partition (`datafs`) | Created [scripts/flash_device.ps1](../scripts/flash_device.ps1) flashing exact `partitions/tankview_4mb.csv` offsets (`0x1000`, `0x8000`, `0x11000`, `0x20000`, `0x360000`) via `esptool.py` + `mklittlefs` (`196,608 B`) — **`[PHYSICAL HARDWARE]` PASS** |
| **`HW-DEF-07`** | `Core 0 panic'ed: Stack canary watchpoint triggered (Storage)` on first 1 Hz prediction tick | Consolidated `StoragePrediction` task (`3,584 B` stack) allocated `ControlStateSnapshot` + `StorageWorkItem` + `PersistedPumpSession[8]` + `PersistedConsumptionObservation[8]` + `snprintf` simultaneously (`~3,936 B`) | Moved `cSnap` & `wi` to single-threaded `static` in `src/main.cpp`, scoped `sessBuf`/`obsBuf` non-overlapping in `PredictionEngine.cpp`, and raised `TASK_STORAGE_STACK_BYTES` to `5,120 B` (net `-2,048 B` vs two separate tasks) — **`[PHYSICAL HARDWARE]` PASS (`0` panics)** |
| **`HW-DEF-08`** | `datafs` and `webui` both reported `155,648/196,608 B` and history reads targeted `/webui/history/...` | `LittleFsAdapter` shared the global Arduino `LittleFS` singleton, so mounting `webui` replaced `datafs`'s VFS mount | Added a dedicated `mutable fs::LittleFSFS fs_` member per `LittleFsAdapter` instance — **`[PHYSICAL HARDWARE]` PASS (`datafs=233472/393216B`, `webui=155648/196608B index=OK`)** |
| **`HW-DEF-09`** | Incoming WebSocket text frames (`subscribe`/`ping`) silently dropped after transient HTTP buffer refactor | `Esp32HttpServerTransport::handleWsRequest()` read `self->reqBodyBuf_` (`nullptr`) | Replaced with transient per-frame `malloc(pkt.len + 1U)` bounded by `WS_MAX_MESSAGE_BYTES` in `Esp32HttpServerTransport.cpp` — **`[COMPILE-TIME]` PASS** |
| **AP/UI UX** | Connecting to `TankView-035DEC` during provisioning gave `404` on deep paths and no offline dashboard option | `CaptivePortal` lacked catch-all 404 redirect & Local AP handoff; `StaticFileServer` lacked SPA fallback | Added `HTTPD_404_NOT_FOUND` -> `http://192.168.4.1/` redirect, on-demand Wi-Fi scan, token-protected `/api/prov/local-ap` (`ACCESS_POINT` handoff), and SPA `/index.html.gz` fallback — **SPA `/settings` `200 OK` `[PHYSICAL HARDWARE]` PASS** |

### Measured `esp32dev_prod_wifi` Silicon & Live HTTPS Telemetry (`[PHYSICAL HARDWARE]`)
- **Firmware & Memory**: `SketchBin = 1,338,064 B` (`78.53%` of `app0`, `357.3 KiB` free), static DRAM `96,292 B` (`29.4%`), boot `FreeHeap = 111,504 B`, **live HTTPS (`443`) + STA idle `FreeHeap = 103,720 B` (`MinFreeHeap = 103,680 B`, `LargestBlock = 102,388 B`, `Frag = 1.3%`)**, `PSRAM = 0 B`.
- **Dual LittleFS Isolation**: `datafs (0x390000) = MOUNTED 233,472/393,216 B` | `webui (0x360000) = MOUNTED 155,648/196,608 B index=OK` (`PROD_LITE` `91.01 KiB` staged).
- **Live HTTPS (`https://192.168.0.2`, `MTN_4G_854DDB`, cert `fp=2c6b95419144b072`, `sn=TV2-SN-20260001`)**:
  - `GET /` (`200 OK`, `576 B`, `CSP=YES`, gzip), `GET /settings` (`200 OK`, SPA fallback), `/favicon.png` (`200`, `4,173 B`), `/theme-init.js` (`200`, `382 B` gz), `/a/i--mFEMJ.js` (`200`, `51,299 B` gz), `/a/DufssY.css` (`200`, `6,943 B` gz).
  - `GET /api/v1/device` (`200 OK`, `HSTS=max-age=31536000`), `GET /api/v1/auth/status` (`200 OK`, `TLS_ACTIVE`), `GET /api/v1/firmware/status` (`401`), `GET /api/v1/security/status` (`401`), spoofed `Origin: https://evil.example` (`403 origin_rejected`).
- **Tasks & Safety (`TasksOk=YES`)**: `5` active tasks (`ControlSafety` Core 1 `HwmFree=1,852 B`, `MaxUs=2,321 µs`, `Missed=0`; `Storage` Core 0 `5,120 B`; `DisplayUI`; `Network`; `AuthWorker`; `Prediction` `Run=NO`); `0` panics, `0` resets, `0` `bootloader_mmap` errors; `BLE = COMPILED_OFF`; `Pump = LOCKOUT Mode=OFF RelayLockedOff=YES RelayEnergized=NO`; `GLCD = NOT_READY (ST7567@0x3F)` (verify display power/I2C on bench).
