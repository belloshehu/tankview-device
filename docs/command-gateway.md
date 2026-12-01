# TankView 2.0 Centralized CommandGateway

## 1. Purpose & Single Control Authority
`CommandGateway` (`lib/WebServer/CommandGateway.h`) is the **single asynchronous command boundary** between Core 0 network/API clients (REST, web dashboard, future BLE, mobile app, cloud) and Core 1 deterministic control (`ControlSafetyTask` -> `SafetyManager` -> `PumpController`). Network handlers NEVER touch GPIO, relays, or `PumpController` directly.

## 2. Priority Hierarchy & Bounds
- **Queue Depth**: Bounded `CMD_GATEWAY_QUEUE_DEPTH = 8`.
- **Result Retention**: Bounded ring buffer of `16` outcomes queryable via `GET /api/v1/commands/{id}` and broadcast on WS topic `command.result`.
- **Priority Tiers**:
  - `0`: `GCMD_PUMP_EMERGENCY_STOP` (preempts tail normal commands if queue is full).
  - `1`: `GCMD_PUMP_STOP` (preempts normal commands).
  - `2`: Normal operational/config commands (`GCMD_PUMP_START_MANUAL`, `GCMD_PUMP_SET_MODE`, `GCMD_SENSOR_SET_SELECTION`, `GCMD_FAULT_ACKNOWLEDGE`, `GCMD_FAULT_RESET`, `GCMD_PREDICTION_RESET`, `GCMD_NETWORK_SCAN`, `GCMD_NETWORK_RECONNECT`, `GCMD_CONFIG_PATCH`).
- **Deduplication & Expiration**: Rejects duplicate `clientDedupKey` within `60 s` (`409 DUPLICATE_COMMAND`) and expires queued commands after `CMD_DEFAULT_EXPIRY_MS` (`30 s`).

## 3. Phase 10 Pre-Execution Session Revalidation
`CommandGateway::revalidatePendingAuthorizations()` runs from `WebServerManager::tick()` before Core 1 executes queued remote commands:
- Any pending remote command whose session expired, was revoked, had its `credentialRevision` incremented (password change), or lost its required RBAC permission is immediately removed and marked `GSTATE_REJECTED` (`SESSION_REVOKED_OR_EXPIRED`).
- **Local physical safety independence**: Physical button commands (`GSRC_PHYSICAL_BUTTON`) and `GCMD_PUMP_EMERGENCY_STOP` never require network authentication or session revalidation.

## 4. Non-Blocking Core 1 Drain
Core 1 calls `CommandGateway::dequeueNext()` with **`timeoutMs = 0` (non-blocking)**, draining up to 4 commands per 25 ms tick and routing every pump/mode/fault/sensor action through `SafetyManager` and `PumpController` (`GPIO25` remains locked OFF in production).
