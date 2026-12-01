# TankView 2.0 Granular Permission Matrix (22 Permissions × 4 Roles)

## 1. Role Permission Matrix (`AuthorizationManager`)

| # | Permission | VIEWER | OPERATOR | SERVICE_TECHNICIAN | ADMINISTRATOR |
|---|---|---|---|---|---|
| 1 | `PERM_DEVICE_READ` | YES | YES | YES | YES |
| 2 | `PERM_SENSOR_READ` | YES | YES | YES | YES |
| 3 | `PERM_SENSOR_CONFIGURE` | NO | NO | NO | YES |
| 4 | `PERM_SENSOR_CALIBRATE` | NO | NO | YES | YES |
| 5 | `PERM_PUMP_READ` | YES | YES | YES | YES |
| 6 | `PERM_PUMP_START` | NO | YES | NO | YES |
| 7 | `PERM_PUMP_STOP` | NO | YES | NO | YES |
| 8 | `PERM_PUMP_MODE_CHANGE` | NO | YES | NO | YES |
| 9 | `PERM_PUMP_CONFIGURE` | NO | NO | NO | YES |
| 10 | `PERM_SAFETY_READ` | YES | YES | YES | YES |
| 11 | `PERM_FAULT_ACKNOWLEDGE` | NO | YES | YES | YES |
| 12 | `PERM_FAULT_RESET_REQUEST` | NO | NO | YES | YES |
| 13 | `PERM_HISTORY_READ` | YES | YES | YES | YES |
| 14 | `PERM_STATISTICS_READ` | YES | YES | YES | YES |
| 15 | `PERM_PREDICTION_READ` | YES | YES | YES | YES |
| 16 | `PERM_PREDICTION_RESET` | NO | NO | NO | YES |
| 17 | `PERM_NETWORK_READ` | NO | NO | YES | YES |
| 18 | `PERM_NETWORK_CONFIGURE` | NO | NO | NO | YES |
| 19 | `PERM_SYSTEM_DIAGNOSTICS` | NO | NO | YES | YES |
| 20 | `PERM_USER_MANAGE` | NO | NO | NO | YES |
| 21 | `PERM_SECURITY_CONFIGURE` | NO | NO | NO | YES |
| 22 | `PERM_SECURITY_AUDIT_READ` | NO | NO | NO | YES |

## 2. REST API Route-to-Permission Mapping
- **Public (`isPublic = true`)**: `GET /device`, `/capabilities`, `/status`, `/auth/status`, `/auth/setup/status`; `POST /auth/setup`, `/auth/login`, `/auth/recovery`, `/auth/ownership-transfer` (note: setup/login/recovery/transfer still require HTTPS/TLS in production!).
- **Self-Service Auth (`PERM_DEVICE_READ`)**: `GET /auth/session`, `/auth/me`, `/auth/csrf`, `/auth/sessions`; `POST /auth/logout`, `/auth/ws-ticket`, `/auth/password/change`; `DELETE /auth/sessions/{id}` (non-admins restricted to own sessions only).
- **User Management (`PERM_USER_MANAGE`)**: `GET/POST /users`, `GET/PATCH/DELETE /users/{id}`, `POST /users/{id}/password/reset`, `POST /users/{id}/sessions/revoke`.
- **Security Audit (`PERM_SECURITY_AUDIT_READ`)**: `GET /security/audit`.
- **Sensors & Calibration**: `GET /sensors*`, `GET /calibration*` -> `PERM_SENSOR_READ`; `PUT /sensors/selection` -> `PERM_SENSOR_CONFIGURE`; `POST /calibration/{start,sample,commit,cancel}` -> `PERM_SENSOR_CALIBRATE`.
- **Pump & Commands**: `GET /pump/{status,config}`, `GET /commands/{id}` -> `PERM_PUMP_READ`; `POST /pump/start` -> `PERM_PUMP_START`; `POST /pump/stop` -> `PERM_PUMP_STOP`; `PUT /pump/mode` -> `PERM_PUMP_MODE_CHANGE`; `PATCH /pump/config`, `PATCH /config` -> `PERM_PUMP_CONFIGURE`.
- **Safety & Faults**: `GET /safety/*`, `GET /faults*` -> `PERM_SAFETY_READ`; `POST /faults/acknowledge` -> `PERM_FAULT_ACKNOWLEDGE`; `POST /faults/reset` -> `PERM_FAULT_RESET_REQUEST`.
- **History, Stats & Predictions**: `GET /history/*` -> `PERM_HISTORY_READ`; `GET /statistics*` -> `PERM_STATISTICS_READ`; `GET /predictions*` -> `PERM_PREDICTION_READ`; `POST /predictions/reset` -> `PERM_PREDICTION_RESET`.
- **Network & Diagnostics**: `GET /network/*` -> `PERM_NETWORK_READ`; `POST /network/{scan,reconnect}` -> `PERM_NETWORK_CONFIGURE`; `GET /system/*` -> `PERM_SYSTEM_DIAGNOSTICS`.

> **Safety Invariant**: No permission or role in this table can override `SafetyManager` interlocks or the production physical relay OFF lock (`GPIO25`).
