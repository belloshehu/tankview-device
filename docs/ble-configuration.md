# TankView 2.0 — BLE Configuration Synchronization (Phase 15)

BLE reuses `SensorConfigurationService` directly with zero duplicate configuration stores. All mutations validate `expectedConfigRevision` so stale mobile writes can never silently overwrite newer Web Dashboard or GLCD changes.

```mermaid
sequenceDiagram
    participant App as Mobile App
    participant BLE as BleConfigurationAdapter
    participant CFG as SensorConfigurationService (Authoritative)
    participant Web as Web Dashboard / GLCD

    App->>BLE: MSG_CONFIG_GET_REQ
    BLE->>CFG: getCurrentConfig()
    BLE-->>App: MSG_CONFIG_SNAPSHOT_RSP (configRevision = 7)
    App->>BLE: MSG_CONFIG_PATCH_REQ (expectedRev = 7, pumpLimits)
    BLE->>BLE: Enforce Safety Bounds (maxRunSec > 0, start < stop)
    alt Revision Matches (7 == 7)
        BLE->>CFG: updatePumpConfig() -> configRevision = 8
        BLE-->>App: MSG_CONFIG_SNAPSHOT_RSP (configRevision = 8)
        BLE-->>App: Indicate MSG_TELEMETRY_CONFIG_EV (rev = 8)
        CFG-->>Web: Next snapshot reflects configRevision = 8
    else Stale Revision (7 != 8)
        BLE-->>App: Indicate MSG_ERROR_RSP (ERR_CONFIG_CONFLICT)
    end
```

- **Factory Default Preserved**: `FLOAT_SWITCH` remains factory-default primary sensor; `FLOAT_SWITCH`, `RESISTIVE_REED`, `PRESSURE_HX710`, and `NONE` are supported.
- **Safety Invariant**: Mandatory safety limits (e.g., `maxContinuousRuntimeSec == 0`) are rejected with `ERR_SAFETY_REJECTED`.
