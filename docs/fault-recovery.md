# TankView 2.0 — Emergency Shutdown, Lockout & Controlled Fault Recovery

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 5 Implemented (Compile + Native Unity Verified)

---

## 1. Distinction Between Acknowledgement, Clearing, Reset & Restoration

TankView strictly separates four distinct operational concepts (Phase 5 Section 18):

1. **Acknowledging a Fault (`acknowledgeFault` / `acknowledgeAllActiveFaults`)**:
   - Marks `FaultRecord::acknowledged = true` and logs `FAULT_ACKNOWLEDGED`.
   - May temporarily mute the audible buzzer (`GPIO13`) without extinguishing the critical Red LED (`GPIO33`).
   - **NEVER** clears an active unsafe condition, never exits `LOCKOUT`, and never authorizes pump activation.
2. **Condition Clearing (`markConditionCleared`)**:
   - Triggered automatically when monitored evidence confirms the underlying unsafe condition is no longer present.
   - Sets `FaultRecord::recoveryEligible = true`. Non-latched informational/warning faults auto-archive to `history_[]`; latched/lockout faults remain active until explicit reset.
3. **Resetting a Fault Lockout (`requestFaultReset(authorized)`)**:
   - Requires explicit operator authorization (confirmed via GLCD Confirmation dialog defaulting to `Cancel`).
   - Verifies configuration validity and confirms `areAllLockoutFaultsRecoveryEligible() == true`.
   - Clears eligible faults into `history_[]`, logs `LOCKOUT_CLEARED`, and transitions to `SafetyState::RECOVERY_PENDING` with a conservative stabilization window (`10 s`).
   - **NEVER directly energizes the pump.**
4. **Restoring Normal Operation**:
   - Occurs only after `RECOVERY_PENDING` stabilization expires with valid sensors, valid configuration, no active critical faults, and subject to `PumpMode` and production safety policy.

---

## 2. Emergency Shutdown Flow

```mermaid
flowchart TD
    TRIG["Emergency Stop / Critical Trip\n(triggerEmergencyStop or evaluate() stopFault)"] --> GUARD{"Re-entrancy guard\ninShutdownCallback_?"}
    GUARD -- "Yes" --> RET["Return safely\n(No recursive loop)"]
    GUARD -- "No" --> T0["Start microsecond timer\nt0 = clock_.micros()"]
    T0 --> CB["Invoke ImmediateShutdownFn\n-> PumpController::emergencyStop()"]
    CB --> OFF["relay_.forceOff() (GPIO25 = LOW)\nCancel all queued REQUEST_START\nFinalize active PumpSessionRecord\nTransition PumpState -> FAULT_LOCKOUT"]
    OFF --> T1["Record lastShutdownLatencyUs = t1 - t0\nLog PUMP_SHUTDOWN_COMMANDED\nLatch SafetyState::LOCKOUT"]
```

---

## 3. Fault Lockout & Controlled Recovery Diagram

```mermaid
flowchart TD
    LOCK["SafetyState::LOCKOUT\nPumpState::FAULT_LOCKOUT\nRed LED Steady"] --> ACK["User Inspects & Acknowledges\n(Optional Buzzer Mute)"]
    ACK --> STILL["Lockout STILL ACTIVE\nRed LED Remains Steady"]
    STILL --> SW["Attempt Sensor Switch or Factory Reset?"]
    SW --> PRES["Unrelated Active Lockout\nPRESERVED (Never Bypassed!)"]
    STILL --> RST["User Requests Fault Reset\n(GLCD Confirm: Cancel Default)"]
    RST --> CHK{"Authorized &&\nConfig Valid &&\nAll Lockout Faults\nrecoveryEligible?"}
    CHK -- "No" --> DENY["Log RECOVERY_REJECTED\nRemain in LOCKOUT"]
    CHK -- "Yes" --> CLR["Archive Cleared Faults to History\nLog LOCKOUT_CLEARED\nEnter RECOVERY_PENDING (10 s)\nRelay Remains OFF"]
    CLR --> WAIT["Wait Stabilization Cooldown\n(Starts Rejected: RESTART_DELAY_ACTIVE)"]
    WAIT --> RESTORE["Transition -> NORMAL / DEGRADED\n(Pump Remains OFF Until Explicit Demand)"]
```

---

## 4. Optional Auto-Retry Boundary

- `AutoRetryConfig::enabled` defaults to **`false`**.
- Critical faults and latched lockout faults are **never** auto-retried.
- If explicitly enabled in future verified deployments for transient non-critical faults, retries are strictly bounded by `maxRetries` (default `2`) and `retryCooldownSec` (default `120 s`), escalating immediately to latched `CRITICAL` lockout if exhausted.
