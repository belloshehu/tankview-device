# TankView 2.0 Versioned REST API (`/api/v1`)

## 1. Versioning & Wire Contract
- Every endpoint is strictly namespaced under `/api/v1/*` and specified in [openapi.yaml](api/openapi.yaml).
- All responses use `Content-Type: application/json; charset=utf-8`, `Cache-Control: no-store`, and `X-Content-Type-Options: nosniff`.
- Maximum JSON request body size is **2,048 bytes** (`413 PAYLOAD_TOO_LARGE` above limit).
- All JSON numeric fields reject `NaN` / `Infinity` (`400 MALFORMED_JSON`).

## 2. Standard Envelope
Success:
```json
{
  "success": true,
  "data": { ... },
  "meta": {
    "apiVersion": "v1",
    "requestId": "req-101",
    "configRevision": 3
  }
}
```
Error:
```json
{
  "success": false,
  "error": {
    "code": "PERMISSION_DENIED",
    "message": "Insufficient role permission",
    "detail": "PUMP_START"
  },
  "meta": {
    "apiVersion": "v1",
    "requestId": "req-102",
    "configRevision": 3
  }
}
```

## 3. Endpoint Domains (63 Implemented Endpoints)
- **Public Discovery (3)**: `GET /device`, `/capabilities`, `/status`.
- **Authentication, Sessions & Recovery (14)**: `GET /auth/status`, `/auth/setup/status`, `/auth/session`, `/auth/me`, `/auth/csrf`, `/auth/sessions`; `POST /auth/setup`, `/auth/login`, `/auth/logout`, `/auth/ws-ticket`, `/auth/password/change`, `/auth/recovery`, `/auth/ownership-transfer`; `DELETE /auth/sessions/{id}`.
- **User Management & Security Audit (8)**: `GET/POST /users`, `GET/PATCH/DELETE /users/{id}`, `POST /users/{id}/password/reset`, `POST /users/{id}/sessions/revoke`, `GET /security/audit`.
- **Sensors & Calibration (9)**: `GET /sensors`, `/sensors/status`, `GET/PUT /sensors/selection`, `GET /calibration`, `/calibration/{sensor}`, `POST /calibration/{start,sample,commit,cancel}`.
- **Pump & Async Commands (7)**: `GET /pump/status`, `GET/PATCH /pump/config`, `POST /pump/start`, `POST /pump/stop`, `PUT /pump/mode`, `GET /commands/{id}`.
- **Configuration (2)**: `GET/PATCH /config` (supports optimistic `configurationRevision` conflict detection -> `409 CONFIG_REVISION_CONFLICT`).
- **Safety & Faults (6)**: `GET /safety/status`, `/safety/capabilities`, `/faults`, `/faults/{id}`, `POST /faults/acknowledge`, `POST /faults/reset`.
- **History, Statistics & Predictions (10)**: `GET /history/{sessions,levels,float-transitions,observations,faults}` (cursor paginated, max 5/page), `GET /statistics{,/pump,/water,/faults}`, `GET /predictions{,/models,/diagnostics}`, `POST /predictions/reset`.
- **Network & System Diagnostics (9)**: `GET /network/{status,config,scan}`, `POST /network/{scan,reconnect}`, `GET /system/{health,tasks,storage,time}`.

## 4. Measured vs. Estimated & Float-Switch Truthfulness
- For `FLOAT_SWITCH`, water-level endpoints return `waterLevelPct: null` and explicit threshold state; TankView never fabricates percentages or volumes for a binary float switch.
- All predictive responses carry explicit `measurementSource` / `physicalPredictivePumpingEnabled: false` flags.
- Network configuration endpoints **never** serialize Wi-Fi passwords or AP keys.

## Phase 13 Extensions (Analytics, Energy, Calibration Preview, Export & Backup)
- `GET /api/v1/analytics/summary` (`PERM_STATISTICS_READ`, `RL_HISTORY_QUERY`): Bounded scan (`<= 50` sessions, `<= 30` observations via 5-record chunks) returning min/avg/median/max filling duration, completed/interrupted/abnormal counts, depletion summary, and integrated `EnergyEstimator` output.
- `GET /api/v1/energy/config` (`PERM_STATISTICS_READ`) & `PATCH /api/v1/energy/config` (`PERM_PUMP_CONFIGURE`, CSRF): Configures rated kW (preferred) or mechanical HP + efficiency (`0.15..1.00`), `NGN` default currency, and user-entered tariff (never hardcoded).
- `GET /api/v1/calibration/preview` (`PERM_SENSOR_READ`): Returns firmware-validated staged calibration curve (`points[]`, `rawSpan`, `referenceSpan`, `countsPerUnit`, `previewValid`) prior to commit. `POST /api/v1/calibration/sample` also rejects unstable `sampleSpread` with `422 UNSTABLE_CALIBRATION_SAMPLE`.
- `GET /api/v1/export/{sessions|levels|float-transitions|observations|faults}?format=csv|json&limit=1..20&cursor=N` (`PERM_HISTORY_READ`): Bounded paginated export with CSV formula-injection neutralization and zero credentials.
- `GET /api/v1/config/backup` (`PERM_SECURITY_CONFIGURE` / ADMIN only): Export-only sanitized JSON configuration backup (`sanitized: true`, `importSupported: false`, zero Wi-Fi passwords, password hashes, session tokens, or private keys).
