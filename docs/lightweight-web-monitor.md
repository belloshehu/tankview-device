# TankView 2.0 — Lightweight Read-Only Web Monitoring Interface

**Organization**: Sightek Nigeria Limited  
**Website**: `sightek.net`  
**Target Hardware**: ESP32-WROOM-32 (`ESP32-D0WD-V3`, `4 MiB` Flash, `0 B` PSRAM, existing PCB & GPIOs, ST7567 GLCD contrast `200U`)

---

## 1. Architecture Summary

The embedded web server in production profiles (`ENABLE_WEB_READONLY_MONITOR=1`, `ENABLE_WEBSOCKET=0`) now serves a **strictly read-only, single-page, vanilla HTML + CSS + JS + inline SVG** water level monitoring interface (`web/` → packed via `scripts/pack_monitor.mjs` into `data/www/index.html.gz`).

- **Zero frameworks & zero npm runtime dependencies**: Pure vanilla HTML5, CSS3 (with `@media (prefers-color-scheme: dark)` and `@media (prefers-reduced-motion: reduce)`), vanilla ES6 JavaScript, and inline SVG.
- **Zero external CDNs, fonts, or internet dependencies**: 100% offline-autonomous over TankView's unique password-protected WPA2-PSK SoftAP (`TankView-<ID>`, `192.168.4.1`) or local Wi-Fi STA.
- **Administrative boundary**: All device configuration, pump control, calibration, password management, factory reset, and maintenance are handled through the **TankView mobile application via Bluetooth (BLE)** and the local **GLCD + 2-button interface**.
- **Transport (Approved Option 1A)**: Direct plain HTTP Port 80 (`http://192.168.4.1`) over WPA2-PSK encrypted Wi-Fi for strictly read-only monitoring — eliminates browser self-signed certificate warnings, reduces page load to `< 15 ms`, and reclaims **`~42 KiB` runtime heap** (plus `~3 KiB` redirector stack) for simultaneous Wi-Fi + BLE coexistence on `0 B` PSRAM.
- **Asset Storage (Approved Option 2A)**: Served from the existing approved `192 KiB` `webui` LittleFS partition (`partitions/tankview_4mb.csv` unchanged) at `/www/index.html.gz` (`8.80 KiB` gzipped, `4.86%` of `webui` partition — well under the `20 KiB` budget, zero extra `app0` Flash consumed).

---

## 2. Public Read-Only API Contract (`GET /api/v1/public/status`)

Implemented in `lib/WebServer/ApiRouter.cpp` (`ApiRouter::handleGetPublicStatus`):

- **Allowed HTTP Route in Production**: `GET /api/v1/public/status` (and static `GET /` → `/www/index.html.gz`).
- **Response Fields**:
  - `deviceName`, `deviceId`, `uptimeSec`
  - `water`: `sensorType` (`PRESSURE_HX710` | `RESISTIVE_REED` | `FLOAT_SWITCH` | `NONE`), `sensorStatus` (`GOOD` | `CHECK_SENSOR` | `CALIBRATION_NEEDED` | `UNAVAILABLE`), `measurementValid`, `source` (`MEASURED` | `DISCRETE` | `ESTIMATED` | `STALE` | `UNAVAILABLE`), `ageMs`, `capacityLiters`, `levelPct` (`null` for float switch), `volumeLiters` (`null` for float switch), `floatState` (`FULL` | `BELOW_FULL` | `LOW` | `UNAVAILABLE` | `null`), `estimatedLevelPct` (advisory only, strictly separate from direct measurement)
  - `pump`: `state` (`RUNNING` | `OFF` | `COOLDOWN` | `STOPPED_PROTECTION`), `mode` (`AUTOMATIC` | `MANUAL` | `OFF`), `running`, `todayDurationSec`, `todayDurationReliable`
  - `estimate`: `available`, `targetLabel` (`Full` | `Next refill`), `timeToTargetSec`, `source`
  - `health`: `category` (`NORMAL` | `ATTENTION_REQUIRED` | `PUMP_STOPPED_PROTECTION`), `label` (`System operating normally` | `Attention required` | `Pump stopped for protection`), `warnings` (plain-English messages only, zero raw fault codes)
  - `bleAvailable`: `bool`
- **Polling Discipline (`web/app.js`)**: Non-overlapping `2.5 s` HTTP polling with `4 s` `AbortController` timeout, automatic pause when `document.hidden` is true, immediate refresh on tab return, automatic Stale (`> 10 s`) and Disconnected indicators with bounded backoff (`3 s .. 8 s`).

---

## 3. Removed / Disabled HTTP Endpoints & Web Services (Production)

Under `ENABLE_WEB_READONLY_MONITOR=1` and `ENABLE_WEBSOCKET=0`, the following HTTP surfaces are **genuinely compiled out** (rejected with `404 Not Found` or `405 Method Not Allowed`):

| Category | Disabled / Removed HTTP Routes | Enforcement |
|---|---|---|
| Pump Control | `POST /api/v1/pump/start`, `POST /api/v1/pump/stop`, `PUT /api/v1/pump/mode`, `PATCH /api/v1/pump/config`, `GET /api/v1/pump/*` | Not registered (`405` / `404`), compiled out |
| Configuration & Display | `GET/PATCH /api/v1/config`, `GET /api/v1/config/backup`, `GET/PUT /api/v1/display/config`, `GET/PATCH /api/v1/energy/config` | Compiled out (`405` / `404`) |
| Sensor Selection & Calibration | `PUT /api/v1/sensors/selection`, `GET /api/v1/sensors*`, `GET/POST /api/v1/calibration/*` | Compiled out (`405` / `404`) |
| Web Authentication & Users | `POST/GET/DELETE /api/v1/auth/*`, `GET/POST/PATCH/DELETE /api/v1/users*`, `GET /api/v1/security/*` | Compiled out (`405` / `404`); `AuthenticationManager` preserved internally for BLE |
| Firmware OTA & Factory Reset (HTTP) | `POST /api/v1/firmware/upload`, `/api/v1/firmware/*`, `POST /api/v1/system/factory-reset` | Compiled out (`405` / `404`); `FirmwareUpdateManager` & `FactoryResetManager` preserved for GLCD/BLE/USB |
| Diagnostics, Faults & History (HTTP) | `/api/v1/faults*`, `/api/v1/safety/*`, `/api/v1/history/*`, `/api/v1/statistics*`, `/api/v1/predictions*`, `/api/v1/analytics/*`, `/api/v1/export/*`, `/api/v1/diagnostics/*`, `/api/v1/maintenance/*`, `/api/v1/system/*`, `/api/v1/network/*`, `/api/v1/commands/*` | Compiled out (`405` / `404`) |
| WebSockets | `GET /ws/v1` | `ENABLE_WEBSOCKET=0`, `clients_[]` stripped from DRAM (`404`) |
| HTTPS Server (`esp_https_server`) | Port 443 TLS + Port 80 redirector | Disabled in read-only monitor mode (saves `~45 KiB` runtime RAM & `esp_https_server` Flash) |

**Preserved Underlying Firmware Services**: `BleManager` (NimBLE GATT + `BleSecurityManager`), `AuthenticationManager` (PBKDF2-HMAC-SHA256 for BLE), `CommandGateway`, `SafetyManager`, `FaultManager`, `DomesticFaultTranslator`, `PumpController`, `SensorManager` (Float / Reed / Pressure HX710B), `PredictionEngine`, `StorageManager` (NVS + `datafs`), `WiFiManager` (WPA2 SoftAP + STA + fallback), `MenuManager` (GLCD + 2-button), `IndicatorController` (bounded domestic buzzer + Red/Green LEDs), and dual-core FreeRTOS task isolation.

---

## 4. Removed Frontend Dependencies

The legacy `dashboard/` Preact SPA and `scripts/build_dashboard.mjs` were removed, eliminating **all** frontend npm packages from the repository:
- Runtime: `preact`, `@preact/signals`, `lucide-preact`
- Build/Tooling: `vite`, `@preact/preset-vite`, `tailwindcss`, `@tailwindcss/vite`, `typescript`, `typescript-eslint`, `eslint`, `@eslint/js`, `vitest`, `@testing-library/preact`, `happy-dom`

Replacement: Zero-dependency `web/` (`index.html`, `styles.css`, `app.js`) packed by `scripts/pack_monitor.mjs` using only Node.js built-ins (`node:fs`, `node:zlib`, `node:crypto`).

---

## 5. Before-and-After Resource Comparison (`[COMPILE-TIME MEASURED]`)

| Metric | Before (Phase 18.1 Preact SPA + Full HTTP/HTTPS/WS) | After (Lightweight Read-Only Monitor) | Savings |
|---|---:|---:|---:|
| `esp32dev_prod_wifi` Firmware Flash (`app0` `1,664 KiB`) | `1,342,393 B` (`78.8%`) | **`1,142,453 B` (`67.0%`)** | **`-199,940 B` (`-195.25 KiB`, `-14.9%`)** |
| `esp32dev_prod_wifi` Static DRAM (`320 KiB`) | `96,772 B` (`29.5%`) | **`93,392 B` (`28.5%`)** | **`-3,380 B` (`-3.30 KiB`)** |
| `esp32dev_prod_connected` (Wi-Fi + BLE) Flash | `1,608,081 B` (`94.4%`) | **`1,416,817 B` (`83.1%`)** | **`-191,264 B` (`-186.78 KiB`, `-11.9%`)** |
| `esp32dev_prod_connected` Static DRAM | `111,480 B` (`34.0%`) | **`108,112 B` (`33.0%`)** | **`-3,368 B` (`-3.29 KiB`)** |
| `webui` LittleFS Staged (`data/www/`, `192 KiB` part.) | `91,106 B` (`88.97 KiB` / `46.3%`, 14 files) | **`9,548 B` (`9.32 KiB` / `4.86%`, 2 files)** | **`-81,558 B` (`-79.65 KiB`, `-89.5%`)** |
| Main Page Asset (`/www/index.html.gz`) | `54,449 B` (`53.17 KiB`) | **`9,012 B` (`8.80 KiB`, `< 20 KiB` target)** | **`-45,437 B` (`-83.4%`)** |
| Estimated Runtime Heap Reclaimed (No TLS/Redir80) | `~45 KiB` consumed by TLS + Redir80 | **`0 B`** | **`+~45 KiB` free runtime heap** |

---

## 6. Remaining Physical Hardware Validation & Limitations

- `[SIMULATED / BROWSER PREVIEW]` Completed: All sensor modes (Pressure, Multi-step Reed, Float Switch, Protection Stop, Unavailable/Disconnected) and light/dark/mobile/desktop layouts verified visually in headless Chrome serving the real `data/www/index.html.gz` bundle.
- `[PHYSICAL HARDWARE VERIFIED]` Completed on `TV-035DEC` (`COM3`, `ESP32-D0WD-V3 rev 3.1`, MAC `70:4b:ca:03:5d:ec`) via `scripts/flash_device.ps1 -Env esp32dev_prod_connected -Port COM3 -IncludeWebUi`:
  - Clean `POWER_ON` boot with zero crashes or WDT resets; `webui` (`0x360000`) mounted (`index=OK`), `nvs` & `datafs` untouched.
  - Measured live runtime memory (Wi-Fi STA UP + HTTP Port 80 `READONLY_HTTP` running, `PSRAM=0 B`): **`FreeHeap=89,868 B` (`87.8 KiB`)**, **`MinFreeHeap=89,828 B`**, **`LargestBlock=86,004 B` (`84.0 KiB`)**, `Pressure=NORMAL`.
  - Live HTTP verification on `http://192.168.0.5`: `GET /` (gzip) → `200 OK` (`Content-Encoding: gzip`, strict CSP, `X-Frame-Options: DENY`), `GET /api/v1/public/status` → `200 OK`, `POST /api/v1/pump/command` → `405 Method Not Allowed`; live browser rendering confirmed working by user.
- `[PHYSICAL HARDWARE]` Remaining extended validation:
  - Live Android & iOS direct SoftAP (`TankView-035DEC` → `http://192.168.4.1`) check, simultaneous BLE + Wi-Fi coexistence heap check, wired float/reed/pressure sensor bench tests, and 72-hour continuous stability soak.
- Known limitation: Local monitoring traffic over HTTP Port 80 relies on Layer-2 WPA2-PSK encryption (unique per-device Wi-Fi password); it must never be exposed directly to the public internet.
