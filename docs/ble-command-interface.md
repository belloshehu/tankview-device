# TankView 2.0 — BLE Command Execution Interface (Phase 15)

## 1. Single Control Authority

Every BLE command (`PUMP_START_MANUAL`, `PUMP_STOP`, `PUMP_EMERGENCY_STOP`, `PUMP_SET_MODE`, `SENSOR_SET_SELECTION`, `CONFIG_PATCH`, `FAULT_ACKNOWLEDGE`, `FAULT_RESET`, `PREDICTION_RESET`, `NETWORK_SCAN`, `NETWORK_RECONNECT`) is routed exclusively through `BleCommandAdapter -> CommandGateway (GSRC_BLE) -> Core 1 SafetyManager -> PumpController`. **BLE callbacks never manipulate relays or sensors directly.**

```mermaid
sequenceDiagram
    participant App as Mobile App (react-native-ble-plx)
    participant BLE as Core 0 BleManager + Security
    participant GW as CommandGateway (GSRC_BLE)
    participant C1 as Core 1 SafetyManager + PumpController

    App->>BLE: Write CHR_CONTROL_RX (MSG_COMMAND_REQ, reqId, dedupKey, cfgRev)
    BLE->>BLE: Verify LESC Link + Active RBAC Session + Permission + cfgRev
    BLE->>GW: submit(GatewayCommand{source=GSRC_BLE, expiresAtMs})
    GW-->>BLE: QUEUED / ACCEPTED (numericId, commandId)
    BLE-->>App: Indicate CHR_CONTROL_RESULT_IND (QUEUED — NOT pump running!)
    C1->>GW: dequeueNext() [Non-Blocking]
    C1->>C1: SafetyManager Vet (Lockouts, Max Runtime, Sensor Health, GPIO25 OFF)
    C1->>GW: updateResult(COMPLETED or REJECTED + structured reason)
    BLE-->>App: Indicate CHR_CONTROL_RESULT_IND (Final Authoritative State)
```

## 2. Safety & Idempotency Rules

- **Acceptance != Execution**: GATT write completion or `QUEUED` acknowledgement never implies the pump started.
- **Duplicate & Expiry Protection**: Duplicate `dedupKey` returns `ERR_DUPLICATE_COMMAND`; commands expire monotonically via `ttlSec` (`<= 60 s`) and are never auto-replayed on reconnect.
- **Preserved Restrictions**: `GPIO25` physical relay remains locked OFF and `physicalPredictivePumpingEnabled` remains `false`.
