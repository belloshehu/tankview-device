# TankView 2.0 Role-Based Access Control (RBAC)

## 1. Default-Deny Least-Privilege Design
`AuthorizationManager` (`lib/Authentication/AuthorizationManager.h`) enforces a centralized, **default-deny** 4-role × 22-permission model across all REST endpoints, WebSocket topics, and queued `CommandGateway` operations. Any unmapped route or unknown role evaluates to **DENY**.

## 2. Role Hierarchy & Operational Scope
```mermaid
flowchart LR
    V["VIEWER<br/>Read-only monitoring,<br/>history, stats, predictions"]
    O["OPERATOR<br/>VIEWER + pump start/stop,<br/>mode change, fault ack"]
    S["SERVICE_TECHNICIAN<br/>Time-bounded grant (expires on reboot):<br/>VIEWER + calibration, fault reset,<br/>network read, system diagnostics"]
    A["ADMINISTRATOR<br/>Full local management:<br/>all 22 permissions including<br/>users, security & audit"]

    V --> O
    V --> S
    O --> A
    S --> A
```

### Key Separation-of-Duties Invariants
1. **`VIEWER`**: Cannot start/stop the pump, cannot change modes, cannot read network configs/system internals, cannot access user management or security audit logs.
2. **`OPERATOR`**: Can request manual start, stop, mode change, and fault acknowledgment, but CANNOT reconfigure sensors/thresholds, CANNOT reset latched critical faults, CANNOT manage users, and CANNOT read security audit logs.
3. **`SERVICE_TECHNICIAN`**: Explicitly time-bounded (monotonic TTL, automatically invalidated on reboot); can calibrate sensors, request fault resets, and inspect system/network diagnostics, but CANNOT start the pump remotely, CANNOT manage user accounts, and CANNOT read/alter security audit policies.
4. **`ADMINISTRATOR`**: Holds all 22 permissions, protected against deleting/disabling/demoting the last active admin — **and still CANNOT bypass `SafetyManager`, hardware interlocks, or the physical relay OFF lock**.

For the complete 22-permission × endpoint × WebSocket topic table, see [permission-matrix.md](permission-matrix.md).
