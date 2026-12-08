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
