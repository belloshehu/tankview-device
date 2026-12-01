# TankView 2.0 — Subsystem Service Lifecycle (Phase 14)

## 1. Service Dependency & Degradation Lifecycle

```mermaid
stateDiagram-v2
    [*] --> Stopped
    Stopped --> Initializing : ApplicationCoordinator stage N
    Initializing --> Running : Self-check OK
    Initializing --> Degraded : Optional subsystem unavailable
    Running --> Throttled : ResourceManager ELEVATED / HIGH
    Throttled --> Running : 3 healthy samples + 8 KiB hysteresis
    Throttled --> Shed : ResourceManager CRITICAL (non-critical only)
    Shed --> Throttled : Recovery threshold met
    Running --> Faulted : Hardware / Storage / Comm failure
    Faulted --> Running : Authorized recovery or auto-reconnect
```

## 2. Service Criticality Tiers

| Tier | Subsystems | Behavior Under `PRESSURE_CRITICAL` |
|---|---|---|
| **Tier 0 — Life & Equipment Safety (Core 1)** | `SafetyManager`, `PumpController`, `SensorManager`, Hardware WDT | **Never throttled, never shed, zero heap allocation** |
| **Tier 1 — Local Operator Interface (Core 1)** | GLCD display, physical buttons, LED/buzzer indicators | **Never shed**; always reflects safety lockout & active alarms |
| **Tier 2 — Essential Local Control Plane (Core 0)** | `WiFiManager`, `AuthenticationManager`, `CommandGateway`, Core REST `/health`, `/pump/*` | Remains active; rejects excess WS clients |
| **Tier 3 — Telemetry & Persistence (Core 0)** | `WebSocketManager`, `StorageManager` history writes, `ApiRouter` history queries | Cadence reduced (`2x`/`4x`), pagination clamped (`50`/`20`/`10`) |
| **Tier 4 — Deferrable Workloads (Core 0)** | Historical CSV/JSON exports (`/export/*`), `PredictionEngine` background training | Shed (`HTTP 503 RESOURCE_RESTRICTED`) or deferred until pressure recovers |
