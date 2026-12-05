# TankView 2.0 — Physical Wi-Fi Stability & Extended Operation Test Guide

**Scope**: Preliminary Hardware Testing Phase (Phase 16 Baseline, Pre-Phase 17)  
**Target Hardware**: ESP32 Dev Module (`ESP32-D0WD-V3`, 4 MiB Flash, 0 B PSRAM, existing V2 PCB)  
**Safety Invariant**: Physical pump relay (`GPIO25`) remains **LOCKED OFF** (`RelayLockedOff=YES`, `RelayEnergized=NO`) throughout all tests. Never energize the pump or alter `partitions/tankview_4mb.csv`.

---

## 1. Pre-Test Setup & Serial Logging

1. Connect the ESP32 to the host PC over USB (`COM3`, `115200` baud).
2. Confirm the GLCD contrast remains readable (`ST7567` default regulator ratio, `contrast_ = 200`).
3. Start capturing serial output to a timestamped log file before beginning tests (example in PowerShell using PlatformIO's serial monitor or Python `pyserial`):
   ```powershell
   & "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe" device monitor -p COM3 -b 115200 | Tee-Object -FilePath "wifi_soak_$(Get-Date -Format 'yyyyMMdd_HHmmss').log"
   ```
4. Verify the boot summary prints `[BOOT] StartupSummaryComplete TasksOk=YES` and `[WIFI_DIAG]` emits on state transitions and every `30 s` without printing any Wi-Fi password, AP secret, or auth token.

---

## 2. Ten Functional & Fault-Injection Scenarios

| # | Scenario | Procedure | Pass Criteria |
|---|---|---|---|
| **1** | **Initial Wi-Fi provisioning** | Boot unprovisioned (or start provisioning from GLCD). Connect phone/laptop to `TankView-XXXXXX` using the 10-char WPA2 key shown on the GLCD. Open `http://192.168.4.1/`, scan, submit router SSID + WPA2 password. | Portal reports `CONNECTED` + assigned LAN IP. `[WIFI_DIAG]` shows `state=PROVISION sta=CONNECTED` and NVS credentials saved (`Creds=SAVED` on next boot). Zero passwords printed to Serial. |
| **2** | **Connection after device restart** | Press EN/RST or power-cycle ESP32 (do **not** erase NVS). | Boot log shows `[SUB] WiFi=CONNECTING(Creds=SAVED SSID=<your_ssid>)`, transitions cleanly to `state=CONNECTED sta=CONNECTED`, obtains LAN IP, starts `web=UP` and `mDNS`. |
| **3** | **Provisioning portal shutdown** | Wait past the `15 s` confirmation grace period after Scenario 1 (or cancel provisioning when STA is already connected). | `[WIFI_DIAG]` transitions `ap=PROV -> ap=OFF` while `state=CONNECTED sta=CONNECTED` stays up with **zero** unexpected disconnects (`unexp=0`). If a router momentarily drops STA during radio switch, automatic reconnect completes within `5–10 s` without reboot. |
| **4** | **Router restart** | Power off router for `60–120 s` (and optionally test a longer `>15 min` outage). Power router back on. | `[WIFI_DIAG]` logs `disc=UNEXPECTED raw=200(BEACON_TIMEOUT)` (or `8/201`), enters `state=RECON_WAIT`, backs off (`5s -> 10s -> 20s -> 40s ...` capped at `300s`), never permanently halts in `CONN_FAIL`, and automatically returns to `state=CONNECTED` + `web=UP` when the router returns—**no ESP32 reboot required**. |
| **5** | **Temporary internet outage** | Unplug router WAN/modem cable (keep Wi-Fi LAN up) for `10 min`, then restore WAN. | `[WIFI_DIAG]` stays `state=CONNECTED sta=CONNECTED ip=<lan_ip> unexp=0`. NTP times out harmlessly after `15 s` and retries every `300 s`. Local dashboard remains 100% reachable throughout. |
| **6** | **Weak Wi-Fi signal** | Move ESP32 or attenuate router until `rssi` reads `-78` to `-88 dBm`; observe for `10 min`. | Connection remains stable or recovers automatically with bounded backoff on beacon timeout (`raw=200`) / handshake timeout (`raw=15/204`) without halting or rebooting. |
| **7** | **Wi-Fi and BLE coexistence** | Keep `ble=ADVERTISING(adv=Y)` active while connected to Wi-Fi; scan and connect from a BLE test app (e.g., nRF Connect) and read Device Information / Discovery characteristics while refreshing the web dashboard. | Wi-Fi remains `state=CONNECTED`, zero watchdog resets (`rst=POWER_ON`), `heap` remains stable above `40 KiB`, and Core 1 `ControlSafety` maintains `Missed=0`. |
| **8** | **Dashboard access** | Open `http://<assigned_ip>/` (and `http://tankview-XXXXXX.local/`) before and after Scenario 4 (router restart). | Dashboard loads before disconnect, becomes unreachable during router outage, and automatically becomes accessible again (`web=UP`, `starts` incremented) after Wi-Fi reconnects—without restarting the ESP32. |
| **9** | **Resource pressure** | Open multiple dashboard tabs / WebSocket connections + trigger BLE discovery + historical API queries while monitoring `[WIFI_DIAG]`. | `ResourceManager` (`press=NORMAL/ELEVATED/HIGH`) throttles noncritical features smoothly without disabling Wi-Fi, without rebooting, and without rapid `web` start/stop oscillation. |
| **10** | **Extended Wi-Fi operation** | Execute Sections 3 & 4 below. | Meets all quantitative criteria in Sections 3 & 4. |

---

## 3. Mandatory 1-Hour Continuous Operation Test

Run this test after Scenarios 1–9 pass:

1. Ensure the ESP32 is powered from a clean, stable `5 V` USB/board supply (`>= 500 mA` peak headroom for Wi-Fi TX bursts) and connected to the target router in `LOCAL_WEB` profile with BLE advertising enabled.
2. Start serial log capture (`115200` baud) and note start time (`T0`).
3. Leave the dashboard open in a browser on the same LAN, polling/viewing live telemetry continuously.
4. At `T + 15 min`, disconnect WAN (internet) for `5 min` and restore at `T + 20 min`.
5. At `T + 35 min`, reboot the Wi-Fi router and verify automatic recovery by `T + 40 min`.
6. Continue uninterrupted until `T + 60 min`.

### 1-Hour Quantitative Pass Criteria

Inspect the captured serial log (expect ~120 periodic `[WIFI_DIAG]` lines plus event transitions):

- **Zero unexpected reboots**: `up` increases monotonically to `>= 3600 s` and `rst` never changes mid-run (no `WDT`, `PANIC`, or `BROWNOUT`).
- **Zero unprovoked disconnections**: Outside the intentional `T + 35 min` router reboot, `unexp` does not increase (`delta unexp == 0` during stable intervals) and `connDur` advances continuously.
- **Automatic recovery**: After the `T + 35 min` router reboot, `[WIFI_DIAG]` returns to `state=CONNECTED sta=CONNECTED` and `web=UP` without resetting the ESP32.
- **Stable heap (0 B PSRAM budget)**:
  - `heap` does not exhibit a downward monotonic leak over the hour.
  - `minHeap` stays `>= 32,768 B` (`>= 32 KiB`) and `block` stays `>= 24,576 B` (`>= 24 KiB`).
  - `press` never reaches `CRITICAL`.
- **WebServer stability**: `web=UP` continuously whenever `sta=CONNECTED`; `stops` increases only during the deliberate router reboot.
- **Real-time & safety isolation**: Core 1 `ControlSafety` reports `Missed=0`; physical pump relay remains `RelayLockedOff=YES`, `RelayEnergized=NO`.
- **Zero secret leakage**: Search the log for your Wi-Fi password and provisioning AP key—must return **0 matches**.

---

## 4. Extended Stability Soak Test (6 to 24+ Hours)

Once the 1-hour test passes, run an overnight / multi-day soak (`>= 6 hours`, target `24 hours`):

1. Capture `[WIFI_DIAG]` continuously to disk (`~2,880` lines over `24 hours`).
2. Periodically verify dashboard responsiveness from a LAN browser at `T + 2 h`, `T + 6 h`, `T + 12 h`, and `T + 24 h` (check both direct IP and `tankview-XXXXXX.local`).
3. Optionally perform one additional router DHCP lease renewal / reboot mid-soak and verify `EVT_STA_LOST_IP` / `BEACON_TIMEOUT` recovers without manual intervention.
4. Confirm at soak completion:
   - `up >= 21600 s` (6 h) / `>= 86400 s` (24 h) with zero crashes/watchdogs/brownouts.
   - `heap` at hour 24 is within `+-4 KiB` of hour 1 (no memory leak or progressive heap fragmentation).
   - `unexp` remains `0` during stable RF conditions, and any router-induced drop recovered automatically with `reconn` matching recovery count.
   - GLCD stays responsive and readable; `GPIO25` stays OFF throughout.
