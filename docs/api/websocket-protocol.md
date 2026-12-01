# TankView 2.0 WebSocket Protocol (`/ws/v1`)

## 1. Overview
The TankView 2.0 embedded WebSocket server (`lib/WebServer/WebSocketManager.h`) runs on **Core 0** using ESP-IDF's native `CONFIG_HTTPD_WS_SUPPORT = 1` over the single `esp_http_server`/`esp_https_server` instance. It streams coalesced, real-time operational telemetry and asynchronous command outcomes to authenticated clients without ever allowing direct hardware manipulation over WebSocket frames.

## 2. Handshake Authentication & Transport Security
1. **Transport Gate (DEC-SEC-01)**: When `TransportSecurityManager` reports unprovisioned TLS in production, WebSocket upgrades fail closed with HTTP `503`.
2. **Authentication Credentials**: Every upgrade to `/ws/v1` MUST present one of:
   - Valid browser `Cookie: tv_session=<256-bit hex>` plus trusted local `Origin` header,
   - Valid `Authorization: Bearer <256-bit hex>` header, OR
   - Short-lived (`30 s`), single-use ticket issued by `POST /api/v1/auth/ws-ticket` in `X-WS-Ticket: <hex>`.
3. **Zero Unauthenticated Upgrades**: Unauthenticated upgrades are rejected immediately with `401` and logged to `SecurityAuditService` (`AUDIT_UNAUTHORIZED_WS`).
4. **Connection Bounds**: Maximum **4 concurrent WebSocket clients** (`WS_MAX_CLIENTS = 4`). Excess clients receive `503`.

## 3. Envelope Schema (Protocol Version `1`)
Every server-to-client frame uses the bounded JSON envelope (`<= 448 B` per queued slot):

```json
{
  "version": 1,
  "type": "telemetry|event|snapshot|command_result|heartbeat|error",
  "topic": "pump.status",
  "sequence": 42,
  "bootId": "boot-003",
  "timestamp": null,
  "uptimeMs": 124500,
  "data": {}
}
```

- `timestamp` is UTC Unix epoch seconds **only** when `TimeValidity::VALID_SYNCED`; otherwise `null` (never fabricated!).
- `sequence` increments monotonically per emitted frame so clients detect dropped frames (`SEQUENCE_GAP_RESYNC_REQUIRED`).

## 4. Client Actions
Allowed client-to-server JSON actions (max `512 B` frame):
- `{"action":"subscribe","topics":["pump.status","sensor.measurement"]}`
- `{"action":"unsubscribe","topics":["pump.status"]}`
- `{"action":"request_snapshot"}`
- `{"action":"ping"}`

All direct hardware/pump control actions over WebSocket are **strictly rejected** (`ACTION_NOT_PERMITTED_USE_REST`) — commands MUST go through authenticated REST endpoints and `CommandGateway`.

## 5. Topic Registry & Granular RBAC (16 Topics)

| Topic | Required Permission | Allowed Roles |
|---|---|---|
| `device.status` | `PERM_DEVICE_READ` | VIEWER, OPERATOR, SERVICE_TECHNICIAN, ADMINISTRATOR |
| `sensor.measurement` | `PERM_SENSOR_READ` | VIEWER, OPERATOR, SERVICE_TECHNICIAN, ADMINISTRATOR |
| `sensor.health` | `PERM_SENSOR_READ` | VIEWER, OPERATOR, SERVICE_TECHNICIAN, ADMINISTRATOR |
| `sensor.selection` | `PERM_SENSOR_READ` | VIEWER, OPERATOR, SERVICE_TECHNICIAN, ADMINISTRATOR |
| `pump.status` | `PERM_PUMP_READ` | VIEWER, OPERATOR, SERVICE_TECHNICIAN, ADMINISTRATOR |
| `pump.session` | `PERM_PUMP_READ` | VIEWER, OPERATOR, SERVICE_TECHNICIAN, ADMINISTRATOR |
| `command.result` | `PERM_PUMP_READ` | VIEWER, OPERATOR, SERVICE_TECHNICIAN, ADMINISTRATOR |
| `safety.status` | `PERM_SAFETY_READ` | VIEWER, OPERATOR, SERVICE_TECHNICIAN, ADMINISTRATOR |
| `fault.active` | `PERM_SAFETY_READ` | VIEWER, OPERATOR, SERVICE_TECHNICIAN, ADMINISTRATOR |
| `fault.event` | `PERM_SAFETY_READ` | VIEWER, OPERATOR, SERVICE_TECHNICIAN, ADMINISTRATOR |
| `prediction.status` | `PERM_PREDICTION_READ` | VIEWER, OPERATOR, SERVICE_TECHNICIAN, ADMINISTRATOR |
| `prediction.estimate` | `PERM_PREDICTION_READ` | VIEWER, OPERATOR, SERVICE_TECHNICIAN, ADMINISTRATOR |
| `network.status` | `PERM_NETWORK_READ` | SERVICE_TECHNICIAN, ADMINISTRATOR |
| `storage.status` | `PERM_SYSTEM_DIAGNOSTICS` | SERVICE_TECHNICIAN, ADMINISTRATOR |
| `system.health` | `PERM_SYSTEM_DIAGNOSTICS` | SERVICE_TECHNICIAN, ADMINISTRATOR |
| `configuration.changed` | `PERM_SECURITY_CONFIGURE` | ADMINISTRATOR |

## 6. Live Session Revalidation & Backpressure
- **Heartbeats NEVER extend session idle timeout**: `WebSocketManager::tick()` revalidates every connected client's `sessionId` with `extendIdle = false`.
- **Immediate Eviction on Expiry / Revocation / Role Change**: If a session expires, is logged out/revoked, has its password changed (`credentialRevision` mismatch), or has its role changed, `tick()` immediately sends `SESSION_EXPIRED_OR_REVOKED` and closes the socket.
- **Slow-Client Protection**: Per-client outbound ring buffer is capped at `WS_OUTBOUND_QUEUE_PER_CLIENT = 4` slots; after `WS_MAX_DROPPED_BEFORE_EVICT = 8` drops, the slow client is evicted to protect ESP32 DRAM.
