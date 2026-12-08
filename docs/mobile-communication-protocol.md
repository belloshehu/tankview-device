# TankView 2.0 — Unified Mobile & Local Communication Protocol (Phase 18)

**Organization**: Sightek Nigeria Limited  
**REST API Version**: `v1` (`API_VERSION_STR = "1"`)  
**BLE Protocol Version**: `1` (`BLE_PROTOCOL_VERSION = 1`)  
**Scope**: Local LAN Wi-Fi, Direct TankView AP Hotspot (`192.168.4.1`), and Optimized BLE GATT (`esp32dev_prod_connected`)

---

## 1. Unified Command & Safety Authority
All operational commands from **BLE**, **Direct AP Wi-Fi**, **Local LAN REST/WebSocket**, and **GLCD pushbuttons** converge into a single pipeline:
1. Transport security (`HTTPS TLS 1.2` for Wi-Fi / `LESC MITM + RBAC session` for BLE)
2. `AuthorizationManager` default-deny RBAC + CSRF / Origin checks
3. Centralized `CommandGateway` (session revalidation, expiry, idempotent result tracking)
4. Core 1 `PumpController` FSM vetted by `SafetyManager` (mandatory hardware/software interlocks; **never bypassed**).

## 2. Consistent Essential Operation Contract

| Operation | Wi-Fi LAN / Direct AP (`https://<ip>/api/v1/...`) | BLE GATT (`esp32dev_prod_connected`, `lib/Ble/`) | Auth / Role |
|---|---|---|---|
| Device Discovery & Identity | `GET /api/v1/device`, `GET /api/v1/status`, mDNS `_https._tcp` | GAP adv `TankView-<ID>` + `MSG_DEVICE_INFO_REQ` (`0x10`) | Public / Read-Only |
| Device Authentication | `POST /api/v1/auth/setup`, `/login`, `/logout`, `/me` (PBKDF2 + `HttpOnly; SameSite=Strict; Secure` cookie + CSRF) | LESC MITM 6-digit GLCD passkey + `MSG_AUTH_CHALLENGE_REQ`/`VERIFY_REQ` (nonce + PBKDF2) | Public → Session |
| Water Level & Sensor Status | `GET /api/v1/sensors`, `/sensors/status`, WS `water.level`, `sensor.status` | `MSG_LIVE_TELEMETRY_REQ` / `SUB_LIVE_LEVEL` (float-switch non-fabrication preserved) | Public Monitoring / Viewer+ |
| Pump Status | `GET /api/v1/pump/status`, WS `pump.status` | `MSG_LIVE_TELEMETRY_REQ` / `SUB_PUMP_STATE` | Public Monitoring / Viewer+ |
| Pump Start / Stop | `POST /api/v1/pump/start`, `POST /api/v1/pump/stop` (via `CommandGateway`) | `MSG_CMD_PUMP_START` / `MSG_CMD_PUMP_STOP` (via `CommandGateway`) | Operator+ |
| Operating Mode Selection | `PUT /api/v1/pump/mode` (`OFF`, `MANUAL`, `AUTO`) | `MSG_CMD_SET_MODE` | Operator+ |
| Sensor Selection | `GET/PUT /api/v1/sensors/selection` | `MSG_CFG_SENSOR_SET` | Admin |
| Tank Configuration | `GET/PATCH /api/v1/config` | `MSG_CFG_TANK_SET` | Admin |
| Sensor Calibration | `POST /api/v1/calibration/*` (Float/Reed/HX710B) | `MSG_CAL_START` / `MSG_CAL_POINT` / `MSG_CAL_COMMIT` | Admin |
| Fault Monitoring & Ack | `GET /api/v1/safety/status`, `POST /api/v1/safety/acknowledge`, `POST /api/v1/safety/reset-lockout` | `MSG_SAFETY_STATUS_REQ`, `SUB_FAULTS`, `MSG_CMD_FAULT_ACK` | Viewer+ / Operator+ / Admin |
| Predictive Estimates | `GET /api/v1/predictions`, WS `prediction.summary` (explicit `MEASURED`/`ESTIMATED`/`UNAVAILABLE` source tag) | `MSG_PRED_SUMMARY_REQ` / `SUB_PREDICTION` | Viewer+ |
| Wi-Fi Provisioning | CaptivePortal (`192.168.4.1`, `X-Portal-Token`) + `GET/PUT /api/v1/network/*` | `MSG_WIFI_SCAN_REQ`, `MSG_WIFI_PROVISION_REQ` (encrypted LESC link) | Admin |
| Firmware / OTA Status | `GET /api/v1/firmware/status`, `POST /api/v1/firmware/{begin,upload,cancel,reboot,rollback}` | Opcodes `0x76–0x78` (status/progress/recovery only; bulk binary transfer over HTTPS) | Admin + Physical Auth |

## 3. Production Profile Changes Affecting Mobile Application (`mobile-ble-reference/`)
1. **Stripped Extended Endpoints Return `501 FEATURE_DISABLED_IN_PROFILE`**:
   - `/api/v1/analytics/summary`, `/api/v1/energy/config`, `/api/v1/export/*`, `/api/v1/diagnostics/*`, `/api/v1/maintenance/*` (and BLE opcodes `MSG_DIAG_SUMMARY_REQ`, `MSG_DIAG_ACK_REQ`, `MSG_MAINT_RECORD_REQ` return `ERR_NOT_FOUND` when `ENABLE_EXTENDED_DIAGNOSTICS=0`).
   - Mobile apps must inspect `GET /api/v1/system/resources` (`features.*`) or `GET /api/v1/capabilities` to adapt UI tabs dynamically and compute multi-day analytics/charts locally on the phone from paginated `/api/v1/history/sessions` & `/api/v1/history/faults`.
2. **TLS Concurrency Bound (`TLS_MAX_CONCURRENT_SOCKETS = 1`)**:
   - Mobile HTTP/HTTPS clients targeting `192.168.4.1` or LAN IP must serialize REST calls over a single keepalive HTTPS connection (or `Connection: close`) rather than fanning out 4–6 parallel TLS handshakes against `0 B` PSRAM ESP32 hardware.
3. **Wi-Fi-Only Profile (`esp32dev_prod_wifi`)**:
   - Mobile app connects via Direct TankView WPA2 AP (`192.168.4.1`) for provisioning/local control or local LAN mDNS (`https://tankview-<id>.local:443`); BLE scan is gracefully skipped when device profile is `prod-wifi`.
4. **No Firebase Dependency**: Cloud sync remains intentionally absent in Phase 18 (`ENABLE_FIREBASE=0`); `DeviceIdentity::CloudIdentityReadiness` reserves clean Phase 19 extension hooks.
