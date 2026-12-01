# TankView 2.0 — Pump Control Interface & Safety Confirmation

**Implementations:** [PumpControls.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/components/controls/PumpControls.tsx), [commandService.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/services/commandService.ts)

---

## 1. Pump Command Execution Sequence

```mermaid
sequenceDiagram
    autonumber
    participant Op as Operator Browser
    participant UI as PumpControlPanel
    participant CS as commandService.ts
    participant GW as ESP32 Core 0<br/>ApiRouter + CommandGateway
    participant Core1 as ESP32 Core 1<br/>SafetyManager + PumpController

    Op->>UI: Enter bounded durationSec & click Request Manual Start
    UI->>Op: Open native ConfirmationDialog (Cancel autofocused)
    Op->>UI: Confirm Start
    UI->>CS: requestPumpStart(durationSec) [dedup lock active]
    CS->>GW: POST /api/v1/pump/start {durationSec, configurationRevision, commandKey} + X-CSRF-Token
    GW->>GW: Verify cookie session, CSRF, PUMP_START perm, durationSec <= maxManualRuntimeSec
    alt Safety Blocked / Invalid / Conflict
        GW-->>CS: 409 SAFETY_REJECTED or 422 / 403
        CS-->>UI: CommandStatus = REJECTED (pump NEVER flipped to RUNNING)
    else Accepted
        GW-->>CS: 202 Accepted {commandId, status: QUEUED}
        GW->>Core1: Enqueue GatewayCommand
        Core1->>Core1: SafetyManager vets interlocks (GPIO25 stays locked OFF in bench mode)
        Core1-->>GW: COMPLETED or REJECTED
        GW-->>Op: WS command.result + pump.status authoritative update
    end
```

---

## 2. Safety & Control Invariants

- **Mandatory Bounded Manual Runtime**: `POST /api/v1/pump/start` always sends an explicit `durationSec` bounded by `pumpConfig.maxManualRuntimeSec`, plus `configurationRevision` and a unique `commandKey`.
- **Immediate Authorized Stop**: Clicking **Stop Pump** submits `POST /api/v1/pump/stop` immediately with zero artificial confirmation delay and explicitly reminds operators that a browser network stop is **not** an independent hardware emergency stop.
- **No Optimistic Pump Running & No Auto-Retry**: The UI never displays `RUNNING` before authoritative backend telemetry confirms it, locks duplicate in-flight start submissions, and never retries a failed/interrupted `pump/start`.
- **Operating Mode Guard**: `OperatingModeSelector` sends `{ mode, configurationRevision }` to `PUT /api/v1/pump/mode` and renders `PREDICTIVE` disabled (`DEC-SEC-04`).
