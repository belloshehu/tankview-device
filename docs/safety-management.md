# TankView 2.0 — Centralized Safety Management Architecture

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 5 Implemented (Compile + Native Unity Verified — Physical Hardware Pending)

---

## 1. Purpose & Design Mandate

`SafetyManager` (`lib/SafetyManager/SafetyManager.h`, `.cpp`) is the centralized, deterministic, offline-autonomous safety supervisor for TankView 2.0. It extends and implements the Phase 4 `safety::ISafetyAuthorizer` interface while adding:
- Structured fault management (`FaultManager`)
- Seven explicit safety operating states (`SafetyState`)
- Structured per-cycle `SafetyDecision` and read-only `SafetyTelemetrySnapshot`
- Immediate pump deactivation callback (never waits behind ordinary queued commands; can **never** energize a pump)
- Sensor-specific safety policies, conservative overflow-risk handling, abnormal filling detection, system health monitoring, and future hardware/predictive safety boundaries.

> [!IMPORTANT]
> **Production Activation Restriction**: Throughout Phase 5, `SafetyPolicyConfig::productionPhysicalRelayAllowed` is strictly `false` (`PRODUCTION_RELAY_PROHIBITED`) and `Esp32Relay` (`GPIO25`) remains instantiated with `safetyLockedOff = true`. `NORMAL` safety state does **not** automatically authorize physical pump energization.

---

## 2. SafetyManager Architecture Diagram

```mermaid
flowchart TB
    subgraph INPUTS["Read-Only Inputs"]
        SMGR["SensorManager\n(Measurements, Health, Consistency)"]
        PC_TEL["PumpController Telemetry\n& Runtime Windows"]
        CFG["SensorConfigurationService\n(Config Validity, Revision, Storage)"]
        SYS["SystemHealthMonitor\n(Reset Reason, Heap, Loop us, WDT)"]
        DRY["IDryRunEvidenceProvider\n(Default: UNAVAILABLE)"]
        FB["IPumpFeedbackProvider\n(Default: NOT_AVAILABLE)"]
        CAP["HardwareCapabilityRegistry"]
    end

    subgraph CORE["Centralized Safety Core (Phase 5)"]
        FILL["FillingProgressEvaluator\n(Grace, Window, Resolution-Aware)"]
        FM["FaultManager\n(Active[16], History[24], Events[32])"]
        SM["SafetyManager\n(ISafetyAuthorizer + 7 SafetyStates\n+ SafetyDecision + Predictive Boundary)"]
    end

    subgraph ACT["Supervision Outputs"]
        PC["PumpController\n(Sole Relay Owner -> GPIO25 OFF)"]
        IND["IndicatorController\n(Priority LED/Buzzer + Mute)"]
        UI["GLCD MenuManager\n(Critical Alert + Safety & Diag)"]
        TEL["SafetyTelemetrySnapshot\n(Future Web/BLE/Mobile)"]
    end

    SMGR & PC_TEL & CFG & SYS & DRY & FB & CAP --> SM
    SMGR & PC_TEL --> FILL --> SM
    SM <--> FM
    SM -- "Immediate Deactivation Callback\n(NEVER Energizes)" --> PC
    SM --> IND
    SM & FM & SYS --> UI
    SM --> TEL
```

---

## 3. Safety Operating States (`SafetyState`)

| `SafetyState` | Meaning | Start Permitted? | Transition / Recovery Condition |
|---|---|---|---|
| `INITIALIZING` | Boot / pre-init state | Never | Transitions to `NORMAL`, `RESTRICTED`, or `LOCKOUT` after `init()` inspects reset reason and hardware readiness. |
| `NORMAL` | No active restricting faults or warnings | Subject to production lock (`false` on physical V2 relay) | Transitions to `DEGRADED`, `RESTRICTED`, `SHUTDOWN_REQUIRED`, or `LOCKOUT` upon fault detection. |
| `DEGRADED` | Secondary sensor fallback or non-critical warning active | Only within conservative `degradedMaxRuntimeSec` (`900 s`) cap | Returns to `NORMAL` when primary/warning recovers. |
| `RESTRICTED` | Start-inhibiting fault, unverified installation, restart cooldown, or sensorless state | Never | Returns to `NORMAL`/`DEGRADED` when restricting condition & cooldown clear. |
| `SHUTDOWN_REQUIRED` | Active pumping encountered stop/critical/overflow/E-stop fault | Never (immediate deactivation invoked) | Immediately invokes `ImmediateShutdownFn` and transitions to `LOCKOUT` (if latched) or `RESTRICTED`. |
| `LOCKOUT` | Critical latched fault or emergency stop | Never | Exits **only** via authorized `requestFaultReset(true)` once all triggering conditions are cleared (`recoveryEligible`) and config is valid -> enters `RECOVERY_PENDING`. |
| `RECOVERY_PENDING` | Post-reset stabilization cooldown (`10 s`) | Never (prevents immediate post-reset start) | Transitions to `NORMAL`/`DEGRADED` once cooldown expires; never starts pump automatically. |

---

## 4. Safety Authorization Flow (`authorizeStart` / `authorizeContinueRunning`)

```mermaid
flowchart TD
    REQ["PumpController requests\nauthorizeStart() / authorizeContinueRunning()"] --> INIT{"SafetyManager\ninitialized?"}
    INIT -- "No" --> DENY_CFG["DENY: INVALID_CONFIGURATION"]
    INIT -- "Yes" --> ESTOP{"Emergency stop\nactive?"}
    ESTOP -- "Yes" --> DENY_ES["DENY: EMERGENCY_STOP_ACTIVE"]
    ESTOP -- "No" --> PHYS{"Physical relay &&\n!productionAllowed?"}
    PHYS -- "Yes" --> DENY_PROD["DENY: PRODUCTION_RELAY_PROHIBITED"]
    PHYS -- "No" --> SIM{"SIMULATED source &&\n!allowSimulated?"}
    SIM -- "Yes" --> DENY_SIM["DENY: SIMULATED_SOURCE_FORBIDDEN"]
    SIM -- "No" --> LOCK{"LOCKOUT / SHUTDOWN\nor active lockout fault?"}
    LOCK -- "Yes" --> DENY_LOCK["DENY: FAULT_LOCKOUT_ACTIVE"]
    LOCK -- "No" --> CFG{"Config valid &\nnot in progress &\ninstall verified?"}
    CFG -- "No" --> DENY_C["DENY: CONFIG / INSTALL_UNVERIFIED"]
    CFG -- "Yes" --> OVF{"High-level overflow\nactive or runtime over?"}
    OVF -- "Yes" --> DENY_OVF["DENY: INTERLOCK / MAX_RUNTIME"]
    OVF -- "No" --> SENS{"Sensor calibrated,\nfresh, valid & consistent?"}
    SENS -- "No" --> DENY_S["DENY: SENSOR_UNAVAIL / STALE / DISAGREE"]
    SENS -- "Yes" --> COOL{"Restart cooldown /\nRECOVERY_PENDING?"}
    COOL -- "Yes (on start)" --> DENY_CD["DENY: RESTART_DELAY_ACTIVE"]
    COOL -- "No" --> ALLOW["PERMITTED\n(Subject to maxPermittedRuntimeSec)"]
```

---

## 5. Scheduling & Shutdown Latency

- In Phase 5, `SafetyManager::evaluate()` executes deterministically every iteration of the Core 1 main control loop (`src/main.cpp`), strictly ahead of `PumpController::tick()`, with zero network, flash, or blocking display I/O on the safety path.
- `SystemHealthMonitor` profiles every loop iteration via `IClock::micros()` against `SYSTEM_LOOP_BUDGET_US` (`50 ms`) and feeds `Esp32Watchdog` (`5 s`) only when loop execution and task health are valid.
- Immediate shutdown latency is measured in software around `ImmediateShutdownFn` via `IClock::micros()` (`lastShutdownLatencyUs` in `SafetyTelemetrySnapshot`). On host native tests (`MockClock`), software callback execution is deterministic and non-blocking (`< 1 ms`); **physical relay/contactor opening latency has NOT been measured on bench hardware yet** and remains deferred to Phase 18.
