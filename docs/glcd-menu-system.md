# TankView 2.0 — ST7567 Graphical LCD Menu System (Phase 10 Updated)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 10 Updated (30 Views Including Safety, Storage, Predictive AI, Connectivity & Security/Physical Authorization)  
**Primary Implementation**: `lib/MenuManager/MenuManager.h`, `MenuManager.cpp`

---

## 1. Display Hardware & Refresh Discipline

- **Hardware**: Surenoo `2.2"` monochrome `128 × 64` ST7567 I2C GLCD (`LCD_SDA_PIN = 21`, `LCD_SCL_PIN = 22`, `100 kHz`, U8g2 `2.36.18` full `1,024 B` framebuffer).
- **Multicore Isolation**: Owned exclusively by Core 0 `DisplayUiTask` (Priority `1`, `200 ms` / `<= 5 FPS`), reading copy-only snapshots (`ControlStateSnapshot`, `NetworkTelemetrySnapshot`) so slow `100 kHz` I2C transfers never impact Core 1 control or safety timing.
- **Decoupling**: `MenuManager` implements `display::IDisplayScreen` and renders purely through `IGraphicalDisplay`, enabling full headless unit testing against `MockGraphicalDisplay`.

---

## 2. Screen Hierarchy (27 Views)

| `MenuView` | Phase | Key Information Rendered |
|---|---|---|
| `HOME` | P4 | Primary sensor label, mode, pump state, sensor-honest water visualization (never shows Wi-Fi or AP passwords!) |
| `PUMP_STATUS` | P4 | Mode, pump state, commanded relay state, runtime, cooldown, last stop/rejection reason |
| `MAIN_MENU` | P4–P10 | `0: Pump control`, `1: Operating mode`, `2: Sensor settings`, `3: Pump settings`, `4: Safety & Diag`, `5: Connectivity` *(P8)*, `6: Security` *(P10)*, `7: Exit` |
| `PUMP_CONTROL` | P4 | `Manual start` (Confirm), `Stop pump`, `Reset fault`, `Back` |
| `OPERATING_MODE` | P4 | `OFF`, `AUTOMATIC`, `MANUAL`, `PREDICTIVE`, `SERVICE`, `Back` |
| `SENSOR_SETTINGS` | P4 | `Primary sensor`, `Secondary sensor`, `Sensor status`, `Float config`, `Factory reset` (Confirm), `Back` |
| `PRIMARY_SENSOR_SELECT` / `SECONDARY_SENSOR_SELECT` | P4 | `Float switch`, `Reed switch`, `Pressure sensor`, `No sensor` (`*` active; Confirm required) |
| `FLOAT_CONFIG` | P4 | `FloatControlMode` (`Cable Hyst`/`Fixed High`/`Fixed Low`/`Supplem`), `NO`/`NC` toggle, `Back` |
| `PUMP_SETTINGS` | P4 | Context-sensitive: hides `Start %`/`Stop %` for float-only & sensorless configs; shows `Max run` & `Cooldown` |
| `DIAGNOSTICS` | P4 | Configured primary/secondary, active source, sensor health, calibration status, config revision |
| `CONFIRMATION` | P4–P8 | Deliberate confirmation dialog (**always defaults to `Cancel` highlighted**) covering manual start, sensor switch, fault reset, factory reset, model reset, and **network-only reset (`RESET_NETWORK_CONFIG`)** |
| `CRITICAL_FAULT_ALERT` | P5 | Preempts `HOME`/`PUMP_STATUS` whenever critical fault/lockout is active; shows severity, highest fault, ack status, corrective action |
| `SAFETY_MENU` | P5–P7 | `Active faults`, `Recent events`, `Sensor health`, `Pump safety`, `System health`, `Statistics` *(P6)*, `Storage diag` *(P6)*, `Predictive AI` *(P7)*, `Ack / Mute`, `Reset fault`, `Back` |
| `ACTIVE_FAULTS` / `FAULT_DETAIL` / `RECENT_EVENTS` / `PUMP_SAFETY` / `SYSTEM_HEALTH` | P5 | Active fault inspection (never clears on view), event history, HW safety availability (`PhysRly:PROHIBITED`), reset reason/heap/WDT |
| `STATISTICS` / `STORAGE_DIAGNOSTICS` | P6 | Operational totals (omits calendar labels when wall clock unsynced), NVS/LittleFS health, free KB, active/pending queues |
| `PREDICTIVE_AI` / `PREDICTIVE_DETAILS` | P7 | Model readiness, sensor-honest estimates (`MEASURED`/`ESTIMATED`/`UNKNOWN`, float timing-only), confidence, `PhysPred:OFF`, confirmed model reset |
| **`CONNECTIVITY_MENU`** | **P8** | `Wi-Fi Status`, `Start/Stop Prov`, `Reconnect`, `Toggle Wi-Fi`, `Time Sync`, `Reset Network` (`Cancel`-default confirm), `Back` |
| **`CONNECTIVITY_STATUS`** | **P8** | Mode, `NetworkState`, `NetworkAvailability`, SSID, IPv4, RSSI dBm, hostname/mDNS status — **NEVER displays passwords** |
| **`PROVISIONING_ACTIVE`** | **P8** | **Exclusive screen** showing active AP SSID (`TankView-XXXXXX`), **per-device 10-char WPA2 AP password** (only while session is active!), direct-IP fallback `192.168.4.1`, stage, and countdown timer |
| **`TIME_SYNC_STATUS`** | **P8** | `TimeValidity` (`UNSYNCHRONIZED` / `SYNCHRONIZED`), UTC/TZ offset, sync age, and honest offline status |
| **`SECURITY_MENU`** | **P10** | `Security status`, `Auth setup`, `Pwd recovery`, `Transfer owner`, `Revoke all` (`Cancel`-default confirm), `Back` |
| **`SECURITY_STATUS`** | **P10** | Setup state (`PEND`/`DONE`/`CORR!`), user count, active sessions, failed logins, TLS status (`ACTIVE`/`REQD`), audit count, service grants, throttle indicator — **zero secrets** |
| **`PHYSICAL_AUTH_PROMPT`** | **P10** | **Exclusive screen** displaying the active operation-bound, single-use 6-char CSPRNG physical authorization `CODE:` and `180 s` countdown timer |

---

## 3. Sensor-Honest & Security-First Visualization Rules

1. **Float Switch (`FLOAT_SWITCH`)**: Displays binary state (`LOW / DEMAND`, `FULL / OK`, `FAULT`) — never fabricates a numeric tank percentage.
2. **Sensorless (`NONE` / All Unavailable)**: Displays `NO SENSOR` / `LVL: UNKNOWN` — never renders `0%`.
3. **Provisioning Credential Isolation (Phase 8 Rule)**:
   - The per-device WPA2 provisioning password is rendered **exclusively** on `MenuView::PROVISIONING_ACTIVE` while `ProvisioningManager::isActive() == true`.
   - `HOME`, `CONNECTIVITY_MENU`, and `CONNECTIVITY_STATUS` never display any Wi-Fi or AP password.
4. **Safe Defaults on All Destructive Actions**: `CONFIRMATION` always highlights `Cancel` first — including `RESET_NETWORK_CONFIG`, which resets **only** `tv_net` while preserving sensors, calibrations, history, models, and active safety lockouts.
