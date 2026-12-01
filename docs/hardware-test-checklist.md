# TankView 2.0 — Preliminary Hardware Test Checklist

**Date**: `YYYY-MM-DD`  
**Operator**: `____________________`  
**Board / PCB Revision**: `ESP32 DevKit (4 MiB Flash / 0 B PSRAM) + TankView V2 PCB`  
**Firmware Build**: `2.0.0-p16` (`[env:esp32dev_hwtest]`)

---

## Pre-Flight Electrical Safety Gate (ALL MUST BE CHECKED BEFORE POWER-ON)

- [ ] AC mains power is **completely disconnected** from the PCB and test bench.
- [ ] Physical water pump / contactor coil is **disconnected** from relay terminals.
- [ ] Power supply is strictly `5 V` USB or current-limited `5 V` bench supply.
- [ ] Multimeter verified `0.0 V` on `GPIO25` (`PUMP_RELAY_PIN`) and no `3.3 V`/`GND` short.
- [ ] User explicitly authorized firmware upload (`esp32dev_hwtest`) and `webui`-only upload (`0x360000`).
- [ ] Persistent storage (`datafs` @ `0x390000`) was **NOT** erased or formatted.

---

## 25-Test Preliminary Bench Sign-Off Table

| # | Test Name | Key Pass Gate | Status (`PASS`/`FAIL`/`BLOCKED`/`NOT RUN`) | Notes / Serial Evidence |
|---:|---|---|---|---|
| 1 | Standalone ESP32 startup | All 30 startup fields printed, `TasksOk=YES`, `RelayEnergized=NO` | `NOT RUN` | |
| 2 | GPIO verification | `GPIO25 <= 0.1 V`, `GPIO39` non-floating, no shorts | `NOT RUN` | |
| 3 | GLCD initialization | `GLCD=READY(ST7567@0x3F)`, crisp 128×64 UI | `NOT RUN` | |
| 4 | Pushbutton operation | `SW1`/`SW2` debounced, `SW1+SW2` chord stop works | `NOT RUN` | |
| 5 | LED operation | `GREEN` normal, `RED` fault priority | `NOT RUN` | |
| 6 | Buzzer operation | Audible alert + mute without clearing fault | `NOT RUN` | |
| 7 | Float switch acquisition | Clean binary transitions, NO fabricated `%`/volume | `NOT RUN` | |
| 8 | Resistive reed sensor acquisition | Stable `ADC1` (`GPIO36`) under Wi-Fi, open-circuit fault | `NOT RUN` | |
| 9 | Pressure sensor acquisition | `HX710B` (`34/23`) stable, zero I2C (`21/22`) glitch | `NOT RUN` | |
| 10 | Sensor selection & calibration | Safe swap + CRC32 persistence across reboot | `NOT RUN` | |
| 11 | Simulated pump operation | `GPIO25` stays `0.0 V`, deterministic FSM/vetting | `NOT RUN` | |
| 12 | Safety & fault management | Lockout latches, ack doesn't clear, reset leaves pump OFF | `NOT RUN` | |
| 13 | Persistent configuration | Dual-slot NVS survives 3× power cycles intact | `NOT RUN` | |
| 14 | Wi-Fi provisioning | Non-blocking AP -> STA + mDNS, zero secrets logged | `NOT RUN` | |
| 15 | Web dashboard access | Offline SPA from `webui` (`0x360000`), zero external CDNs | `NOT RUN` | |
| 16 | Authentication & RBAC | Fail-closed TLS / PBKDF2 on Core 0 / CSRF / Physical Auth | `NOT RUN` | |
| 17 | WebSocket telemetry | Auth-gated `/ws/v1`, clean disconnect heap recovery | `NOT RUN` | |
| 18 | BLE advertising & pairing | LESC MITM 6-digit passkey + GLCD pairing window | `NOT RUN` | |
| 19 | BLE telemetry | Compact LE frames, float `null` %, clean disconnect | `NOT RUN` | |
| 20 | Historical data recording | `datafs` CRC32 persistence across reboot, `Missed=0` | `NOT RUN` | |
| 21 | Predictive intelligence data collection | Cold-start honesty, `PhysPredPump=DISABLED` | `NOT RUN` | |
| 22 | Predictive maintenance initialization | Uninstalled HW = `NOT_SUPPORTED`, 6 total app tasks | `NOT RUN` | |
| 23 | Multicore task execution | Core 1/Core 0 pinning, `HwmFree >= 512 B`, 0 WDT | `NOT RUN` | |
| 24 | Resource pressure handling | Graceful shedding, zero OOM panic or Core 1 stall | `NOT RUN` | |
| 25 | Extended-duration stability (2–4 h) | 0 resets, stable heap plateau, `RelayOn=NO` 100% | `NOT RUN` | |
