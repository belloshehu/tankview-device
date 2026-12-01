# TankView 2.0 — Pump Command Interface & Arbitration

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 4 Implemented (Compile + Native Unity Verified)

---

## 1. Unified Command Gateway

All control inputs — physical buttons (`MenuManager`), automatic control logic, and future Local Web REST/WebSocket, BLE, Mobile App, Cloud, `PredictionEngine`, `SafetyManager`, and Service Tools — interact with `PumpController` strictly through immutable `PumpCommand` structs ([PumpCommand.h](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/lib/PumpController/PumpCommand.h)).

---

## 2. Command Schema

### 2.1 `PumpCommand` Fields
| Field | Type | Description |
|---|---|---|
| `commandId` | `uint32_t` | Monotonic / unique command identifier used for duplicate detection & auditability |
| `type` | `PumpCommandType` | `EMERGENCY_STOP`, `REQUEST_STOP`, `SET_OPERATING_MODE`, `SET_PRIMARY_SENSOR`, `SET_SECONDARY_SENSOR`, `UPDATE_CONFIGURATION`, `RESET_FAULT`, `REQUEST_START` |
| `source` | `PumpCommandSource` | `AUTOMATIC_CONTROLLER`, `PHYSICAL_BUTTON`, `LOCAL_WEB`, `BLE`, `MOBILE_APP`, `CLOUD`, `PREDICTION_ENGINE`, `SAFETY_MANAGER`, `SERVICE_TOOL`, `SYSTEM` |
| `timestampMs` | `hal::TimeMs` | Monotonic submission timestamp |
| `expiresAtMs` | `hal::TimeMs` | Optional expiry timestamp (`0` = no expiry; expired commands rejected with `EXPIRED_COMMAND`) |
| `requestedDurationSec` | `uint32_t` | Mandatory bounded duration for `MANUAL` start commands (`1 .. maxManualRuntimeSec`) |
| `targetMode` | `PumpMode` | Target operating mode for `SET_OPERATING_MODE` |
| `targetSensor` | `sensors::SensorType` | Target sensor for `SET_PRIMARY_SENSOR` / `SET_SECONDARY_SENSOR` |
| `authorized` | `bool` | Server-side / RBAC / local authorization flag (Phase 10 populates from session RBAC) |
| `configRevision` | `uint32_t` | Optimistic concurrency guard (`0` = wildcard; mismatch rejected with `INVALID_CONFIGURATION`) |
| `reason` | `const char*` | Static human-readable diagnostic reason |

### 2.2 All 18 Command Result Codes (`PumpCommandResultCode`)
| Code | Meaning |
|---|---|
| `ACCEPTED` | Command accepted and executed/scheduled |
| `REJECTED` | Generic policy rejection |
| `ALREADY_RUNNING` | Start requested while pump is already `RUNNING` or `START_PENDING` |
| `ALREADY_STOPPED` | Stop requested while pump is already inactive |
| `INVALID_CONFIGURATION` | Configuration validation failed or `configRevision` mismatch |
| `INVALID_MODE` | Command incompatible with current `PumpMode` (e.g., manual start in `OFF`/`AUTOMATIC`) |
| `SENSOR_UNAVAILABLE` | No healthy calibrated sensor available for requested operation |
| `SENSOR_STALE` | Active sensor reading exceeded `sensorFreshnessLimitMs` |
| `CALIBRATION_REQUIRED` | Active sensor requires calibration before pumping |
| `INSTALLATION_NOT_VERIFIED` | Installation safety verification not completed |
| `CONFIGURATION_IN_PROGRESS` | `PumpState::CONFIGURATION_PENDING` active during sensor switch |
| `SAFETY_LOCKOUT` | `FAULT_LOCKOUT` or `ISafetyAuthorizer` veto active |
| `RESTART_DELAY_ACTIVE` | Anti-short-cycle `COOLDOWN` active |
| `RUNTIME_LIMIT_EXCEEDED` | Requested manual duration, daily runtime cap, or hourly start cap exceeded |
| `UNAUTHORIZED` | Command lacks required authorization (`authorized == false`) |
| `NOT_READY` | Controller still initializing or `PREDICTIVE` mode not yet enabled (Phase 7) |
| `EXPIRED_COMMAND` | Command `expiresAtMs` elapsed before execution |
| `DUPLICATE_COMMAND` | Duplicate `commandId` already processed |

---

## 3. Deterministic Priority Arbitration

`PumpCommandQueue` (fixed capacity `12`, zero dynamic allocation) enforces strict safety-first priority (`commandPriorityRank()`, lower rank executes first). If the queue is full, an incoming higher-priority command (such as `EMERGENCY_STOP` or `REQUEST_STOP`) **evicts** the lowest-priority queued item so stop commands can **never** be starved by queued start commands.

```mermaid
flowchart TD
    IN["Incoming PumpCommand"] --> RANK["Assign Priority Rank (1 = Highest)"]
    RANK --> R1["Rank 1: EMERGENCY_STOP"]
    RANK --> R2["Rank 2: REQUEST_STOP (from SAFETY_MANAGER)"]
    RANK --> R3["Rank 3: REQUEST_STOP (from Button/Web/User/System)"]
    RANK --> R4["Rank 4: SET_OPERATING_MODE -> OFF"]
    RANK --> R5["Rank 5: Sensor / Config Update"]
    RANK --> R6["Rank 6: RESET_FAULT / Other Mode Changes"]
    RANK --> R7["Rank 7: REQUEST_START (Manual)"]
    RANK --> R8["Rank 8: REQUEST_START (Automatic)"]
    RANK --> R9["Rank 9: REQUEST_START (PredictionEngine)"]

    R1 & R2 & R3 & R4 --> CANCEL["Cancel any queued REQUEST_START\nForce immediate safe transition"]
    R5 --> CFGPEND["Enter CONFIGURATION_PENDING\n(Pump forced OFF)"]
    R6 & R7 & R8 & R9 --> VET["Validate expiry, duplicate, auth,\nrevision, mode, cooldown & ISafetyAuthorizer"]
```

---

## 4. Arbitration Invariants
1. **Stop Always Wins Over Start**: Any `EMERGENCY_STOP`, `REQUEST_STOP`, or `SET_OPERATING_MODE(OFF)` cancels all queued `REQUEST_START` commands via `cancelPendingStarts()`.
2. **Duplicate & Stale Protection**: Non-zero `commandId` values are checked against the last executed ID, and `expiresAtMs > 0` commands older than `clock_.millis()` are rejected before execution.
3. **Config Revision Guard**: Remote clients passing a stale `configRevision` cannot trigger unintended pump runs after a local sensor reconfiguration.
