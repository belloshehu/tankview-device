# TankView 2.0 — Phase 18.1 Domestic UX & Single-Admin Architecture

**Organization**: Sightek Nigeria Limited  
**Branch**: `phase18-prod-opt`  
**Hardware Constraints (Unchanged)**: ESP32-WROOM-32 (`4,194,304 B` Flash, `0 B` PSRAM, `partitions/tankview_4mb.csv`, ST7567 128×64 I2C GLCD @ contrast `200U`, `GPIO25` fail-safe pump relay OFF lock).

---

## 1. Domestic Product Philosophy
Phase 18.1 refactors TankView 2.0 from an engineering-heavy console into a simple, reliable domestic water controller usable by ordinary households without technical knowledge or internet connectivity:
- **Zero login wall for monitoring**: Opening the dashboard loads **Home** immediately.
- **3-tab navigation**: **Home** (public), **Control** (administrator), **Settings** (administrator).
- **3 operation modes**: **Automatic**, **Manual**, and **Off** (`PREDICTIVE` and `SERVICE` removed from domestic UI, GLCD, and `PUT /api/v1/pump/mode` in production).
- **Plain-English health & warnings**: `DomesticFaultTranslator` maps internal `SafetyManager` / `FaultManager` codes into 3 simple categories (`Normal`, `Attention required`, `Pump stopped for protection`) while preserving every internal interlock and technical fault code under **Settings → Advanced**.

## 2. Single-Admin Authentication & Temporary Factory Credential
- Controlled by compile-time flags (`include/feature_config.h`): `ENABLE_SINGLE_ADMIN_MODE=1`, `ENABLE_MULTI_USER_MANAGEMENT=0`, `AUTH_MAX_USERS=1`, `AUTH_MIN_PASSWORD_LEN=8` in production builds (`TANKVIEW_PROD_BUILD=1`).
- **Zero plaintext passwords in firmware, dashboard, or NVS**: The temporary factory setup credential (`admin`) is verified strictly via a precomputed salted **PBKDF2-HMAC-SHA256** (`50,000` iterations) digest in `lib/Authentication/AuthenticationManager.cpp`.
- **Mandatory password change gate**: Logging in with the temporary factory credential creates a restricted RAM-only session (`mustChangePassword: true`). `ApiRouter::ensureAuthAndRate()` blocks all pump control, sensor, tank, Wi-Fi, OTA, and reset routes with `403 PASSWORD_CHANGE_REQUIRED` until `POST /api/v1/auth/password/change` sets a personal password (`>= 8` characters, rejecting trivial defaults and strings containing `"admin"`).
- Completing the password change atomically creates the single persisted Administrator in `UserManager`, revokes all temporary sessions, and rotates the session token & CSRF token.
- Multi-user CRUD routes (`/api/v1/users*`) are compiled out in production (`501 FEATURE_DISABLED`).

## 3. Public vs. Protected API Surface (`TANKVIEW_PROD_BUILD=1`)

### Public Read-Only & Auth Bootstrap Endpoints
| Method | Endpoint | Purpose | Sensitive Data Excluded |
|---|---|---|---|
| `GET` | `/api/v1/public/home` | Sanitized domestic Home summary (level, honest `null` `%` for float switch, volume/capacity, pump state/mode, today's reliable runtime, advisory estimate, 3-tier health, plain-English warnings) | Zero credentials, Wi-Fi secrets, heap/task telemetry, raw ADC, or private history |
| `GET` | `/api/v1/device` | Non-sensitive product model, firmware version, hardware rev, uptime | No keys/secrets |
| `GET` | `/api/v1/capabilities` | Supported sensors & 3 domestic modes (`AUTOMATIC`, `MANUAL`, `OFF`) | No secrets |
| `GET` | `/api/v1/status` | Online local availability & time validity | No secrets |
| `GET` | `/api/v1/auth/status`, `/api/v1/auth/setup/status` | Auth enforcement, `singleAdminMode`, `factoryDefaultActive`, TLS status | Never exposes passwords or hashes |
| `POST` | `/api/v1/auth/login`, `/auth/recovery`, `/auth/ownership-transfer` | Password-only admin login (`username` defaults to `"admin"`), physical-challenge recovery/transfer | Rate-limited, PBKDF2 timing-equalized |
| `GET` | `/api/v1/sensors`, `/sensors/status`, `/pump/status`, `/safety/status`, `/predictions`, `/statistics`, `/system/time` | Non-sensitive live status summaries for Home & mobile clients | Zero credentials or configuration secrets |

### Administrator-Protected Endpoints (Session + CSRF + `mustChangePassword == false`)
- **Pump Control**: `POST /api/v1/pump/start`, `POST /api/v1/pump/stop`, `PUT /api/v1/pump/mode`, `GET /api/v1/commands/:id`
- **Configuration (Tightened in Phase 18.1)**: `GET`/`PATCH /api/v1/config`, `GET`/`PATCH /api/v1/pump/config`, `PUT /api/v1/sensors/selection`, `GET`/`PUT /api/v1/display/config`, `GET /api/v1/config/backup`
- **Calibration**: `GET /api/v1/calibration*`, `POST /api/v1/calibration/{start,sample,commit,cancel}`
- **Connectivity**: `GET /api/v1/network/{status,config,scan}`, `POST /api/v1/network/{scan,reconnect}`, `PUT /api/v1/network/mode`
- **Faults, History & Diagnostics (Tightened in Phase 18.1)**: `GET /api/v1/faults*`, `POST /api/v1/faults/{acknowledge,reset}`, `GET /api/v1/history/*`, `GET /api/v1/system/{health,tasks,storage,resources,profile}`, `GET /api/v1/security/{audit,status}`
- **Firmware & Recovery**: `GET /api/v1/firmware/status`, `POST /api/v1/firmware/*`, `POST /api/v1/system/factory-reset`
- **Compiled Out in Domestic Production (`501 FEATURE_DISABLED`)**: `/api/v1/users*`, `/api/v1/analytics/summary`, `/api/v1/export/*`, `/api/v1/diagnostics/*`, `/api/v1/maintenance/*`

## 4. Simplified 5-Item Domestic GLCD Menu Tree (`TANKVIEW_PROD_BUILD=1`)
Preserves verified ST7567 contrast (`200U` default, persisted range `150..235`) and display rotation, plus configurable idle sleep timeout (`Always On`, `30s`, `1m`, `5m` — wakes cleanly on first button press).

```text
Home Screen (SW1: Menu | SW2: SW Stop if running else Pump Control | SW1+SW2: Immediate SW Stop)
└── TankView Menu (5 items)
    ├── 1. Operation mode  -> Automatic | Manual | Off | Back
    ├── 2. Pump control    -> Start pump (Confirm) | Stop pump (SW) | Reset protect (Confirm) | Back
    ├── 3. Settings        -> Water sensor | Display (Contrast / Timeout / Default) | Pump limits | Firmware info | Factory reset (Confirm) | Back
    ├── 4. Connectivity    -> Wi-Fi status | Direct AP info (SSID/Key/IP) | Toggle Direct AP | Wi-Fi mode | Phone setup | Reconnect | Reset Wi-Fi (Confirm) | [Bluetooth] | Back
    └── 5. Back to Home
```

> **Safety Note**: Both the GLCD `Stop pump (SW)` / `SW1+SW2` action and the web `Stop Pump` button are explicitly labeled as **software stop controls**, never misrepresented as an independent hardware emergency stop.

## 5. Dashboard 7 Settings Groups & 6-Step Guided Setup Wizard
- **7 Settings Groups (`/settings`)**:
  1. **Water Level Sensor** (`/settings/sensors`) — Float switch (default), Multi-step reed switch, Pressure sensor
  2. **Tank Settings** (`/settings/tank`) — Height, capacity, shape
  3. **Pumping Settings** (`/settings/pump`) — Sensor-conditional start/stop levels, max runtime, cooldown
  4. **Connectivity** (`/settings/connectivity`) — Direct Wi-Fi, existing Wi-Fi network, optional BLE, network reset
  5. **Display** (`/settings/display`) — Contrast slider (`150..235`, default `200`) and timeout (`Always On / 30s / 1m / 5m`)
  6. **Security** (`/settings/security`) — Change administrator password & Sign Out
  7. **Advanced Settings** (`/settings/advanced`) — Sensor calibration, detailed diagnostics, fault history, firmware info/OTA, factory reset
- **Optional 6-Step Offline Setup Wizard (`/wizard`)**:
  1. Administrator password change → 2. Water level sensor → 3. Tank size & shape → 4. Installation verification / calibration reminder → 5. Pumping limits → 6. Optional Home Wi-Fi (explicit skip keeps Standalone Direct Wi-Fi).
