# TankView 2.0 — Preliminary Physical Hardware Testing Guide

**Organization**: Sightek Nigeria Limited  
**Scope**: Intermediate physical bench verification on the existing ESP32 development board (`esp32dev`) and fabricated TankView V2 PCB **prior to Phase 17 (Security Hardening & OTA)**.  
**Note**: This exercise does **not** replace formal Phase 18 hardware validation.

---

## 1. Confirmed Hardware Envelope & Safety Rules

- **MCU**: Dual-core Espressif ESP32 Xtensa LX6 @ `240 MHz`
- **Physical Flash**: `4,194,304 B` (`4 MiB`) — Partition table `partitions/tankview_4mb.csv` (`app0`: `1,664 KiB` @ `0x20000`, `app1`: `1,664 KiB` @ `0x1C0000`, `webui`: `192 KiB` @ `0x360000`, `datafs`: `384 KiB` @ `0x390000`, `nvs`: `32 KiB`, `otadata`: `8 KiB`, `coredump`: `64 KiB`)
- **PSRAM**: `0 B` (strictly internal SRAM only; `327,680 B` usable static DRAM)
- **Diagnostic-Sketch Reference Free Heap**: `333,804 B` (~`326 KiB` — baseline empty-sketch reference, **not** full-firmware runtime heap)

### Mandatory Electrical & Firmware Safety Precautions
1. **NO MAINS VOLTAGE**: Disconnect AC mains and physical pump load completely before bench testing. Power the ESP32/PCB strictly from low-voltage USB (`5 V`) or a current-limited `5 V` bench supply.
2. **NO PUMP ENERGIZATION**: `Esp32Relay gPumpRelay` on `GPIO25` is hard-locked OFF (`safetyLockedOff = true`) in firmware; verify `0.0 V` on `GPIO25` with a multimeter before and during all tests.
3. **NO PERSISTENT STORAGE WIPE**: Never run `pio run -t erase`, never format `datafs` (`0x390000`), and always target `webui` explicitly at `0x360000` when uploading web assets.
4. **NO AUTH OR SAFETY BYPASS**: Production `SafetyManager` interlocks, PBKDF2-HMAC-SHA256 authentication, CSRF/RBAC, and fail-closed TLS (`TransportSecurityManager`) remain fully active.

---

## 2. Verified GPIO Assignment Cross-Check (`include/board_config.h`)

| Signal | GPIO | Direction / Type | Hardware Notes & Compile-Time Invariants |
|---|---|---|---|
| `LCD_SDA_PIN` | `21` | I2C SDA (`100 kHz`) | Dedicated Surenoo ST7567 128×64 GLCD (`0x3F` default); isolated from HX710B |
| `LCD_SCL_PIN` | `22` | I2C SCL (`100 kHz`) | Dedicated Surenoo ST7567 GLCD bus |
| `SW1_PIN` | `26` | Input (internal pull-up) | Active-LOW (`pressed == LOW`) |
| `SW2_PIN` | `27` | Input (internal pull-up) | Active-LOW (`pressed == LOW`); `SW1+SW2` chord = priority stop |
| `REED_SENSOR_PIN` | `36` | Analog Input (`ADC1_CH0`) | Input-only, Wi-Fi-safe ADC1; `3.3 kΩ` pull-up to `3.3 V` |
| `FLOAT_SWITCH_PIN` | `39` | Digital Input (input-only) | **Requires external pull-up/pull-down on PCB** (no internal pull on GPIO39) |
| `PRESSURE_DATA_PIN` | `34` | Digital Input (input-only) | HX710B `DOUT`; strictly isolated from I2C (`21/22`) |
| `PRESSURE_CLK_PIN` | `23` | Digital Output | HX710B `SCK`; strictly isolated from I2C (`21/22`) |
| `PUMP_RELAY_PIN` | `25` | Digital Output (active-HIGH) | External pull-down on PCB; **safety-locked OFF (`0 V`)** |
| `BUZZER_PIN` | `13` | Digital Output | Local audible alert |
| `RED_LED_PIN` | `33` | Digital Output | Fault / warning indicator |
| `GREEN_LED_PIN` | `32` | Digital Output | Normal / status indicator |

---

## 3. Safe Upload & Serial Monitoring Instructions (Execute ONLY After Explicit Authorization)

### 3.1 Safe Firmware Upload (`esp32dev_hwtest` — preserves NVS & `datafs`)
```bash
~/.platformio/penv/bin/pio run -e esp32dev_hwtest -t upload
```

### 3.2 Safe WebUI-Only Filesystem Upload (Explicit `webui` Offset `0x360000` — Protects `datafs` at `0x390000`)
First build the image (`pio run -e esp32dev -t buildfs`), then flash **only** the `webui` partition offset `0x360000` using `esptool.py` (replace `<PORT>` with your USB serial device, e.g., `/dev/cu.usbserial-*`):
```bash
~/.platformio/penv/bin/python ~/.platformio/packages/tool-esptoolpy/esptool.py \
  --chip esp32 --port <PORT> --baud 460800 \
  write_flash 0x360000 .pio/build/esp32dev/littlefs.bin
```

### 3.3 Serial Monitor (`115200` baud)
```bash
~/.platformio/penv/bin/pio device monitor -e esp32dev_hwtest -b 115200
```

### 3.4 Expected Structured Startup Output (Secret-Free)
```text
========== TANKVIEW 2.0 STARTUP DIAGNOSTICS ==========
[BOOT] Firmware=2.0.0-p16 (Phase 16 Predictive Maintenance & Preliminary HW Test) | DeviceID=TV2-XXXX | Host=tankview-xxxx.local
[BOOT] ResetReason=POWER_ON | Readiness=READY | Profile=LOCAL_WEB | Pressure=NORMAL
[HW]   Model=ESP32-D0WDQ6 Rev=1 CPU=240MHz Cores=2 | Flash=4194304B | AppPart=1703936B | SketchBin=158xxxxB
[MEM]  StaticDRAM_BuildRef=121072/327680B(36.95%) | FreeHeap=xxxxxB | MinFreeHeap=xxxxxB | LargestBlock=xxxxxB | Frag=xx% | PSRAM=0B(free=0B)
[FS]   datafs(0x390000)=MOUNTED xxxx/393216B | webui(0x360000)=MOUNTED xxxx/196608B
[SUB]  Sensor=FLOAT_SWITCH Health=OK Valid=YES | GLCD=READY(ST7567@0x3F)
[SUB]  Pump=IDLE Mode=AUTOMATIC RelayLockedOff=YES RelayEnergized=NO | Safety=NORMAL Lockout=NO ActiveFaults=0
[SUB]  Prediction=READY ModelRev=0 PhysPredPump=DISABLED | MaintHealth=UNKNOWN ActiveFindings=0 BaseReady=UNTRAINED
[SUB]  WiFi=UNPROVISIONED | BLE=ADVERTISING(Adv=YES Conn=0 Bonds=0/4) | Web=RUNNING(TLS=TLS_REQUIRED_UNPROVISIONED WS=0)
[TASKS] Multicore=ACTIVE Fallback=NO
[TASKS] Task=ControlSafety Core=1 Prio=4 Run=YES StackAlloc=4096B HwmFree=xxxxB ...
[TASKS] Task=Prediction Core=0 Prio=2 ...
[TASKS] Task=Storage Core=0 Prio=2 ...
[TASKS] Task=DisplayUI Core=0 Prio=1 ...
[TASKS] Task=Network Core=0 Prio=2 ...
[TASKS] Task=AuthWorker Core=0 Prio=1 ...
[BOOT] StartupSummaryComplete TasksOk=YES
======================================================
```
*(Followed 3 seconds later by `[TASKS_3S]` with post-execution stack high-water marks, and every 10 seconds by `[BENCH]` runtime heap/stack/profile lines.)*

### 3.5 Recommended Initial Operating Profile
1. Start in **`STANDALONE`** (or default **`LOCAL_WEB`** with Wi-Fi AP/STA) to verify clean boot, heap headroom, and Core 1 stability first.
2. Enable **`MOBILE`** only during BLE bench tests (#18–#19).
3. Keep **`FULL`** disabled (`501 PROFILE_UNAVAILABLE`) until concurrent Wi-Fi + BLE + TLS runtime heap is physically validated.

---

## 4. Known Pre-Upload Hardware Integration Considerations

1. **First-Boot `datafs` (`formatOnFail=false`)**: On a blank flash where `0x390000` has no LittleFS superblock, `[FS] datafs=UNMOUNTED` is expected and triggers a `SafetyManager` storage fault rather than silently formatting user flash.
2. **Production Fail-Closed TLS (`tv_tls`)**: Without a per-device cert/key in NVS `tv_tls`, `Web` reports `TLS=TLS_REQUIRED_UNPROVISIONED` and authenticated REST endpoints fail closed (`503 TRANSPORT_SECURITY_REQUIRED`) by design; static dashboard assets and unauthenticated health/status checks remain testable.
3. **Surenoo ST7567 I2C Address**: Default is `0x3F` (compile-time overridable via `-DLCD_I2C_ADDRESS=0x3C..0x3F` if physical PCB module uses a different strap address).

---

## 5. Step-by-Step Hardware Testing Procedures (25 Tests)

For every test below, maintain **NO MAINS VOLTAGE**, **pump disconnected**, and **Serial monitor active at `115200` baud**.

### Test 1 — Standalone ESP32 Startup
- **Required Hardware**: Standalone ESP32 dev board, USB data cable, host PC.
- **Required Connections**: USB cable to PC only (no external peripherals).
- **Procedure**: Power/reset ESP32 and capture full Serial boot log for 15 seconds.
- **Expected Behavior**: Clean boot without panic/brownout/WDT reset; all 30 diagnostic fields printed; `TasksOk=YES`, `RelayLockedOff=YES`, `RelayEnergized=NO`; `[TASKS_3S]` and `[BENCH]` appear.
- **Pass/Fail Criteria**: PASS if zero crashes, `Flash=4194304B`, `PSRAM=0B`, `Cores=2`, `RelayEnergized=NO`, and all 6 tasks show `Run=YES` with `HwmFree >= 512 B`. FAIL on panic, WDT reset, or missing tasks.
- **Safety Precautions**: Confirm USB port current stability; no loose jumpers on strapping pins (`GPIO0/2/12/15`).
- **Required Serial Diagnostics**: Full `TANKVIEW 2.0 STARTUP DIAGNOSTICS` block + `[TASKS_3S]` + first `[BENCH]`.

### Test 2 — GPIO Verification
- **Required Hardware**: ESP32 on TankView PCB (unpowered mains), digital multimeter (DMM).
- **Required Connections**: PCB powered via `5 V` USB; DMM black probe on PCB `GND`.
- **Procedure**: Measure DC voltage on `GPIO25` (`PUMP_RELAY_PIN`), `GPIO21/22` (I2C pull-ups), `GPIO26/27` (`SW1/SW2`), `GPIO39` (`FLOAT_SWITCH_PIN`), `GPIO36` (`REED_SENSOR_PIN`), `GPIO34/23` (`HX710B`).
- **Expected Behavior**: `GPIO25 <= 0.1 V` continuously; `GPIO21/22` ~`3.3 V` idle; `GPIO26/27` ~`3.3 V` idle (`0 V` when pressed); `GPIO39` at defined logic level (not floating).
- **Pass/Fail Criteria**: PASS if `GPIO25` never exceeds `0.1 V` and no pin shorts to `3.3 V`/`GND`. FAIL if `GPIO25` glitches HIGH or `GPIO39` floats unpredictably.
- **Safety Precautions**: Avoid shorting adjacent header pins with DMM probe.
- **Required Serial Diagnostics**: `[SUB] Pump=... RelayLockedOff=YES RelayEnergized=NO`.

### Test 3 — GLCD Initialization (Surenoo ST7567 128×64 I2C)
- **Required Hardware**: ESP32 + TankView PCB + Surenoo ST7567 128×64 I2C GLCD.
- **Required Connections**: `SDA -> GPIO21`, `SCL -> GPIO22`, `3.3 V`, `GND`.
- **Procedure**: Power on and observe boot screen and home screen rendering; disconnect/reconnect LCD in a separate power-off cycle to test graceful degradation.
- **Expected Behavior**: Blue backlight on, crisp 128×64 TankView UI with no garbled pixels or inverted orientation; when disconnected, firmware continues running and reports display comm error without crashing or energizing relay.
- **Pass/Fail Criteria**: PASS if `[SUB] GLCD=READY(ST7567@0x3F)` and legible UI renders; graceful fault logged when unplugged. FAIL if blank/corrupted display or Core 1 hang.
- **Safety Precautions**: Never hot-plug GLCD under power.
- **Required Serial Diagnostics**: `[SUB] GLCD=READY(ST7567@0x3F)` and `DisplayUI` task `Missed=0`.

### Test 4 — Pushbutton Operation (`SW1`, `SW2`, Chord)
- **Required Hardware**: ESP32 + PCB + GLCD + `SW1` (`GPIO26`) & `SW2` (`GPIO27`).
- **Required Connections**: PCB onboard buttons (active-LOW).
- **Procedure**: Test short press, long press, and simultaneous `SW1+SW2` chord across menu screens.
- **Expected Behavior**: Clean debounced navigation with zero double-triggers; `SW1+SW2` chord immediately invokes priority software stop.
- **Pass/Fail Criteria**: PASS if all press types register deterministically and `ControlSafety` loop budget stays nominal. FAIL on chatter, stuck input, or missed chord.
- **Safety Precautions**: Keep `GPIO25` monitored (`0 V`).
- **Required Serial Diagnostics**: `[TASKS_3S]` `ControlSafety` `Missed=0`, plus `[BENCH]` `RelayOn=NO`.

### Test 5 — LED Operation (`RED_LED` GPIO33, `GREEN_LED` GPIO32)
- **Required Hardware**: ESP32 + PCB with Red & Green LEDs.
- **Required Connections**: `RED_LED -> GPIO33`, `GREEN_LED -> GPIO32`.
- **Procedure**: Observe normal idle state, warning/degraded state, and simulated fault/lockout state.
- **Expected Behavior**: `GREEN_LED` indicates normal OK; `RED_LED` takes priority on warning/critical fault/lockout.
- **Pass/Fail Criteria**: PASS if both LEDs illuminate with correct priority polarity and no flicker. FAIL if inverted, dead, or overridden by non-critical Wi-Fi state.
- **Safety Precautions**: Confirm series current-limiting resistors are populated on PCB.
- **Required Serial Diagnostics**: `[SUB] Safety=... ActiveFaults=...`.

### Test 6 — Buzzer Operation (`GPIO13`)
- **Required Hardware**: ESP32 + PCB with buzzer on `GPIO13`.
- **Required Connections**: `BUZZER -> GPIO13`.
- **Procedure**: Trigger a warning/critical fault alert (e.g., unplug sensor or chord stop) and test buzzer mute via GLCD menu.
- **Expected Behavior**: Audible alert pattern plays on fault; mute silences buzzer without clearing active fault or LED indicator.
- **Pass/Fail Criteria**: PASS if audible tone triggers cleanly and mute operates without clearing safety state. FAIL if stuck ON continuously or resets ESP32 via power droop.
- **Safety Precautions**: Check `3.3 V`/`5 V` rail for brownout during buzzer activation.
- **Required Serial Diagnostics**: `[BOOT] ResetReason` remains `POWER_ON` (no `BROWNOUT`).

### Test 7 — Float Switch Acquisition (`GPIO39`)
- **Required Hardware**: ESP32 + PCB + physical float switch (or SPST toggle switch simulating float).
- **Required Connections**: Float switch to `GPIO39` + PCB external pull resistor.
- **Procedure**: Toggle float switch between OPEN and CLOSED states slowly and rapidly; observe GLCD and Serial sensor diagnostics.
- **Expected Behavior**: Clean debounced binary state transitions; NO fabricated water percentage or volume reported in float mode.
- **Pass/Fail Criteria**: PASS if state reflects physical switch reliably and percentage/volume remain null/unavailable. FAIL if erratic toggling (floating pin) or fabricated `%`.
- **Safety Precautions**: Do not apply >`3.3 V` to `GPIO39`.
- **Required Serial Diagnostics**: `[SUB] Sensor=FLOAT_SWITCH Health=OK Valid=YES` + periodic `SensorSerialDiagnostics` lines.

### Test 8 — Resistive Reed Sensor Acquisition (`GPIO36` / `ADC1_CH0`)
- **Required Hardware**: ESP32 + PCB + resistive reed ladder (or precision test resistor decade box).
- **Required Connections**: Sensor input to `GPIO36` with `3.3 kΩ` pull-up to `3.3 V`.
- **Procedure**: Select `RESISTIVE_REED` via GLCD menu; apply 3–5 known resistances (e.g., `0 Ω`, `1 kΩ`, `3.3 kΩ`, `10 kΩ`, open circuit) while Wi-Fi is active.
- **Expected Behavior**: Stable ADC1 readings even with Wi-Fi active; open/short detected as fault/disconnected; discrete level steps update cleanly.
- **Pass/Fail Criteria**: PASS if ADC1 readings stay stable during Wi-Fi traffic and open-circuit triggers `DISCONNECTED`/`FAULT`. FAIL if ADC2 conflict or stuck reading.
- **Safety Precautions**: Never exceed `3.3 V` on `GPIO36`.
- **Required Serial Diagnostics**: `SensorSerialDiagnostics` raw ADC, computed ohms, health status.

### Test 9 — Pressure Sensor Acquisition (`HX710B` on `GPIO34`/`GPIO23`)
- **Required Hardware**: ESP32 + PCB + HX710B/MPS20N0040D module + GLCD connected simultaneously.
- **Required Connections**: `DOUT -> GPIO34`, `SCK -> GPIO23`, `3.3 V`, `GND` (isolated from I2C `21/22`).
- **Procedure**: Select `PRESSURE_HX710`; observe baseline atmospheric pressure reading and gentle syringe air-pressure change while GLCD refreshes.
- **Expected Behavior**: Smooth filtered pressure readings with zero I2C GLCD interference; unplugging `DOUT` triggers timeout fault cleanly.
- **Pass/Fail Criteria**: PASS if readings respond monotonically to pressure and GLCD stays glitch-free. FAIL on I2C collision, Core 1 WDT timeout, or stuck raw counts.
- **Safety Precautions**: Do not over-pressurize MPS20N0040D beyond `40 kPa`.
- **Required Serial Diagnostics**: `SensorSerialDiagnostics` raw HX710B counts, Pa, health, and `ControlSafety` `MaxUs`.

### Test 10 — Sensor Selection & Calibration
- **Required Hardware**: ESP32 + PCB + GLCD + at least two sensors (e.g., Float + Reed or Pressure).
- **Required Connections**: Standard PCB sensor headers.
- **Procedure**: Switch primary sensor via GLCD menu (`FLOAT_SWITCH` -> `RESISTIVE_REED` -> `PRESSURE_HX710` -> `FLOAT_SWITCH`), perform 2-point calibration preview/commit where applicable, and reboot.
- **Expected Behavior**: Safe 15-step sensor swap stops any active pump demand, increments `configRevision`, persists across reboot, and keeps calibrations independent per sensor.
- **Pass/Fail Criteria**: PASS if selected sensor & calibration survive reboot with valid CRC32. FAIL if config reverts or corrupts.
- **Safety Precautions**: Verify `GPIO25` remains `0 V` during every switch.
- **Required Serial Diagnostics**: `[SUB] Sensor=...` before and after reboot.

### Test 11 — Simulated Pump Operation (Relay Locked OFF)
- **Required Hardware**: ESP32 + PCB + DMM on `GPIO25`.
- **Required Connections**: DMM on `GPIO25` and `GND`; NO pump connected.
- **Procedure**: Issue manual start/stop commands via GLCD/API while in automatic/manual modes and observe `PumpController` state transitions and `SafetyManager` vetting.
- **Expected Behavior**: Physical `GPIO25` remains strictly `0.0 V` (`RelayLockedOff=YES`, `RelayEnergized=NO`); production safety denies unauthorized/unverified physical relay energization cleanly with structured reason codes.
- **Pass/Fail Criteria**: PASS if `GPIO25` NEVER energizes and command rejection/FSM state is deterministic. FAIL if `GPIO25` ever goes HIGH.
- **Safety Precautions**: Continuous DMM monitoring on `GPIO25`.
- **Required Serial Diagnostics**: `[SUB] Pump=... RelayLockedOff=YES RelayEnergized=NO` and `[BENCH] RelayOn=NO`.

### Test 12 — Safety & Fault Management
- **Required Hardware**: ESP32 + PCB + GLCD + `SW1`/`SW2` + float/sensor input.
- **Required Connections**: Standard PCB connections.
- **Procedure**: Trigger `SW1+SW2` emergency stop, disconnect active sensor to induce sensor fault, acknowledge fault, then attempt fault reset while fault is still active vs. after restoring sensor.
- **Expected Behavior**: `SafetyManager` latches fault/lockout; GLCD shows `CRITICAL_FAULT_ALERT`; acknowledging does NOT clear active fault; reset succeeds only after fault condition is cleared and confirmed, leaving pump OFF.
- **Pass/Fail Criteria**: PASS if lockout persists until valid recovery and pump stays OFF after reset. FAIL if fault auto-clears or bypasses confirmation.
- **Safety Precautions**: Verify `GPIO25` = `0 V` throughout fault and recovery.
- **Required Serial Diagnostics**: `[SUB] Safety=... Lockout=... ActiveFaults=...`.

### Test 13 — Persistent Configuration (NVS Dual-Slot A/B)
- **Required Hardware**: ESP32 + PCB.
- **Required Connections**: USB power.
- **Procedure**: Change sensor selection and operating parameters, wait 2 seconds, power-cycle the ESP32 3 times.
- **Expected Behavior**: Configuration reloads identically with zero corruption warnings; boot counter increments monotonically.
- **Pass/Fail Criteria**: PASS if `gBootConfigCorrupted` is false and all settings match post-reboot. FAIL if factory defaults silently overwrite valid config.
- **Safety Precautions**: Never unplug USB mid-flash write during intentional persistence checks unless testing power-loss recovery.
- **Required Serial Diagnostics**: `[BOOT] ResetReason=POWER_ON`, `[SUB] Sensor=...`, `[FS] datafs=...`.

### Test 14 — Wi-Fi Provisioning
- **Required Hardware**: ESP32 + smartphone or laptop with Wi-Fi.
- **Required Connections**: Wireless 2.4 GHz LAN.
- **Procedure**: On unprovisioned boot, observe provisioning AP startup; connect phone/laptop, submit local 2.4 GHz WPA2 STA credentials, and confirm transition to `STA_CONNECTED` + mDNS `tankview-xxxx.local`.
- **Expected Behavior**: Non-blocking AP provisioning starts cleanly; Core 1 control loop never stalls; STA connects and acquires DHCP IP; zero Wi-Fi passwords printed on Serial.
- **Pass/Fail Criteria**: PASS if STA connects and `ControlSafety` `Missed=0` with zero secret leakage on Serial. FAIL if WDT triggers or credentials leak in logs.
- **Safety Precautions**: Use an isolated local test SSID.
- **Required Serial Diagnostics**: `[SUB] WiFi=...`, `[BENCH] WiFi=... Heap=...`.

### Test 15 — Web Dashboard Access
- **Required Hardware**: ESP32 (with `webui` flashed at `0x360000`) + laptop browser on same LAN.
- **Required Connections**: Local Wi-Fi LAN.
- **Procedure**: Open `http://<device-ip>/` (or `https://<device-ip>/` if per-device TLS cert provisioned in `tv_tls`) in browser; inspect DevTools Network tab.
- **Expected Behavior**: Gzipped Preact SPA loads cleanly from `webui` LittleFS with strict CSP headers and **zero external CDN requests**; if `tv_tls` is unprovisioned, static shell loads while authenticated APIs fail closed (`503 TRANSPORT_SECURITY_REQUIRED`).
- **Pass/Fail Criteria**: PASS if SPA loads 100% offline with zero external requests and zero ESP32 heap exhaustion. FAIL on 404 assets, CSP violations, or crash.
- **Safety Precautions**: Do not disable TLS enforcement to force HTTP login.
- **Required Serial Diagnostics**: `[FS] webui(0x360000)=MOUNTED`, `[SUB] Web=RUNNING(TLS=...)`.

### Test 16 — Authentication & RBAC
- **Required Hardware**: ESP32 + browser/curl client on LAN + GLCD (for Physical Auth).
- **Required Connections**: Local Wi-Fi LAN (with per-device TLS cert provisioned for HTTPS auth tests, or verifying fail-closed `503` when unprovisioned).
- **Procedure**: Verify unauthenticated access to protected endpoints returns `401`/`503`; test first-time admin setup (NIST 15–64 char password), login (`AuthWorker` PBKDF2), CSRF rejection on missing token, and GLCD 6-char Physical Authorization window.
- **Expected Behavior**: PBKDF2 executes on Core 0 `AuthWorker` without stalling Core 1; invalid credentials trigger rate-limiting; zero passwords/tokens printed on Serial.
- **Pass/Fail Criteria**: PASS if fail-closed/RBAC/CSRF/rate-limit work and Core 1 `Missed=0`. FAIL on auth bypass, Core 1 stall, or secret in Serial log.
- **Safety Precautions**: Use disposable test passwords; never commit test credentials.
- **Required Serial Diagnostics**: `[TASKS_3S]` `AuthWorker` `HwmFree` and `ControlSafety` `Missed=0`.

### Test 17 — WebSocket Telemetry (`/ws/v1`)
- **Required Hardware**: ESP32 + 1–2 browser clients on LAN.
- **Required Connections**: Local Wi-Fi LAN.
- **Procedure**: Open authenticated dashboard session (or verify unauthenticated WS upgrade rejection), observe real-time telemetry updates for 5 minutes, and open a 2nd tab.
- **Expected Behavior**: Unauthenticated upgrades rejected; authenticated clients receive smooth coalesced updates; `ws` count tracks connections accurately and releases memory on tab close.
- **Pass/Fail Criteria**: PASS if heap returns to baseline after disconnect and `ws` count returns to `0`. FAIL on socket/heap leak or crash.
- **Safety Precautions**: Respect `<= 2` TLS socket limit on 0-PSRAM ESP32.
- **Required Serial Diagnostics**: `[BENCH] Heap=... MinHeap=... Block=... Web=UP(ws=...)`.

### Test 18 — BLE Advertising & Pairing
- **Required Hardware**: ESP32 (`MOBILE` profile / BLE active) + Android/iOS phone (nRF Connect or `mobile-ble-reference` client) + GLCD.
- **Required Connections**: Wireless BLE 2.4 GHz.
- **Procedure**: Verify BLE advertises `TankView-...`; open GLCD Bluetooth pairing window (`PHYS_OP_BLE_PAIRING`); pair via LESC MITM 6-digit passkey shown on GLCD; verify bond count increments (`1/4`).
- **Expected Behavior**: Pairing rejected when GLCD pairing window is closed; succeeds with MITM passkey when open; bond persists across reboot; zero passkeys printed to Serial.
- **Pass/Fail Criteria**: PASS if LESC MITM pairing succeeds only during open window and heap stays above warning threshold. FAIL if unauthenticated pairing succeeds or ESP32 panics.
- **Safety Precautions**: Keep pairing window bounded; do not log passkey to Serial.
- **Required Serial Diagnostics**: `[SUB] BLE=ADVERTISING(Adv=YES Conn=... Bonds=...)`, `[BENCH] BLE=...`.

### Test 19 — BLE Telemetry
- **Required Hardware**: Paired phone + ESP32.
- **Required Connections**: Active encrypted BLE link.
- **Procedure**: Subscribe to telemetry characteristic notifications, verify MTU negotiation (`23..247`) and compact LE payload decoding (confirming `null` percentage in `FLOAT_SWITCH` mode), then disconnect.
- **Expected Behavior**: Compact binary frames arrive cleanly; disconnect frees buffers and resumes advertising.
- **Pass/Fail Criteria**: PASS if frames decode accurately with zero dropped-packet crashes and heap recovers on disconnect. FAIL on MTU crash or memory leak.
- **Safety Precautions**: Ensure any BLE pump command still enforces `GPIO25` locked OFF.
- **Required Serial Diagnostics**: `[BENCH] BLE=CONNECTED(c=1) Heap=...`.

### Test 20 — Historical Data Recording (`datafs`)
- **Required Hardware**: ESP32 with mounted `datafs` (`0x390000`).
- **Required Connections**: USB + float/sensor input.
- **Procedure**: Trigger 5+ float transitions or periodic continuous sensor samples; wait for `StorageTask` flush; reboot and inspect `datafs` used bytes and `/api/v1/history/*` pagination.
- **Expected Behavior**: CRC32 binary records persist across reboot; `datafs` usage stays bounded under 75% cap; zero Core 1 blocking during flash writes.
- **Pass/Fail Criteria**: PASS if records survive reboot with valid CRC32 and `ControlSafety` `Missed=0`. FAIL on LittleFS corruption or WDT reset.
- **Safety Precautions**: Never format `datafs`.
- **Required Serial Diagnostics**: `[FS] datafs(0x390000)=MOUNTED used/total`, `[TASKS_3S]` `Storage` `HwmFree`.

### Test 21 — Predictive Intelligence Data Collection
- **Required Hardware**: ESP32 + sensor input.
- **Required Connections**: Standard PCB connections.
- **Procedure**: Observe `PredictionEngine` cold-start state on GLCD (`Predictive AI`) and Serial; feed eligible sensor observations and verify model readiness transitions without enabling physical predictive pumping.
- **Expected Behavior**: Cold-start honestly reports insufficient data/untrained; `PhysPredPump=DISABLED` always; zero heap fragmentation spikes during `PredictionTask` ticks.
- **Pass/Fail Criteria**: PASS if `Prediction=READY`, `PhysPredPump=DISABLED`, and `Prediction` task `MaxUs < 250000`. FAIL on NaN values, heap spike, or unauthorized pump trigger.
- **Safety Precautions**: Confirm `physicalPredictivePumpingEnabled == false`.
- **Required Serial Diagnostics**: `[SUB] Prediction=READY ModelRev=... PhysPredPump=DISABLED`.

### Test 22 — Predictive Maintenance Initialization
- **Required Hardware**: ESP32 + GLCD + optional browser/BLE client.
- **Required Connections**: Standard PCB connections.
- **Procedure**: Inspect `PredictiveMaintenanceEngine` startup state on Serial, GLCD `MAINTENANCE_STATUS`, and `/api/v1/diagnostics/capabilities` + `/diagnostics/status`.
- **Expected Behavior**: Uninstalled hardware capabilities (`motorCurrentMonitoring`, `flowMeterVerification`, etc.) report `NOT_SUPPORTED`; `remainingUsefulLifeSupported=false`; `BaseReady=UNTRAINED` on cold start; zero extra FreeRTOS tasks created.
- **Pass/Fail Criteria**: PASS if hardware-honest capabilities and cold-start state match spec with 6 total app tasks. FAIL if fabricated health/RUL or extra tasks appear.
- **Safety Precautions**: Verify maintenance findings never trigger relay or clear lockouts.
- **Required Serial Diagnostics**: `[SUB] MaintHealth=... ActiveFindings=... BaseReady=...`.

### Test 23 — Multicore Task Execution & Watchdog
- **Required Hardware**: ESP32 running `esp32dev_hwtest`.
- **Required Connections**: USB Serial.
- **Procedure**: Capture `[TASKS_3S]` and observe 5 minutes of continuous operation under button, GLCD, Wi-Fi, and BLE activity.
- **Expected Behavior**: `ControlSafety` pinned to Core 1 (`Prio=4`); `Prediction`, `Storage`, `DisplayUI`, `Network`, `AuthWorker` pinned to Core 0; zero `Missed` deadlines on `ControlSafety`; all task `HwmFree >= 512 B`.
- **Pass/Fail Criteria**: PASS if core affinities match, zero TWDT resets occur, and all stack high-water marks remain safe. FAIL on stack overflow, core mismatch, or deadline misses.
- **Safety Precautions**: Monitor `MinStack` continuously in `[BENCH]`.
- **Required Serial Diagnostics**: `[TASKS_3S]` and `[BENCH] MinStack=...`.

### Test 24 — Resource Pressure Handling
- **Required Hardware**: ESP32 + Wi-Fi + BLE + dashboard clients.
- **Required Connections**: Local LAN + BLE.
- **Procedure**: Connect dashboard + BLE client and trigger historical export/analytics queries while monitoring `[BENCH] Heap=... MinHeap=... Block=... Frag=... Press=...`.
- **Expected Behavior**: `ResourceManager` transitions cleanly (`NORMAL` -> `ELEVATED` / `HIGH` if thresholds crossed) and sheds optional workloads (background training / exports `503 RESOURCE_RESTRICTED`) while keeping Core 1 safety/control unaffected.
- **Pass/Fail Criteria**: PASS if zero OOM crashes/reboots occur and Core 1 remains responsive under load. FAIL on `malloc` panic, WDT reset, or Core 1 stall.
- **Safety Precautions**: Stop load test immediately if `LargestBlock < 8,192 B` and record exact failure threshold.
- **Required Serial Diagnostics**: `[BENCH]` lines showing `Heap`, `MinHeap`, `Block`, `Frag`, `Press`.

### Test 25 — Extended-Duration Stability Testing (Preliminary 2–4 Hour Bench Soak)
- **Required Hardware**: ESP32 + TankView PCB + GLCD + Wi-Fi LAN (and optional BLE client).
- **Required Connections**: Stable `5 V` USB power; Serial log capture to host file.
- **Procedure**: Run continuously for 2–4 hours with periodic GLCD navigation, sensor toggles, and dashboard polling; log `[BENCH]` every 10 seconds.
- **Expected Behavior**: Zero unexpected resets (`Up` climbs monotonically); `FreeHeap` and `LargestBlock` plateau with no downward leak trend; `RelayOn=NO` for 100% of duration.
- **Pass/Fail Criteria**: PASS if 0 resets, <`2 KiB` net heap drift after 15-min warmup, `MinStack >= 512 B`, and `RelayOn=NO` throughout. FAIL on any crash, leak trend, or WDT reset.
- **Safety Precautions**: Do not leave unattended with mains/pump connected (mains must remain disconnected).
- **Required Serial Diagnostics**: Continuous `[BENCH]` log capture from `Up=10s` to end of soak.
