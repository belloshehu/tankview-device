# TankView 2.0 — Resource Pressure Policy & Hysteresis (Phase 14)

## 1. Pressure State Machine

`ResourceManager` classifies runtime pressure into four deterministic states (enum `PRESSURE_NORMAL`, `PRESSURE_ELEVATED`, `PRESSURE_HIGH`, `PRESSURE_CRITICAL`; serialized over REST as `"NORMAL"`, `"ELEVATED"`, `"HIGH"`, `"CRITICAL"`). Escalation is immediate on threshold breach; recovery requires **3 consecutive healthy samples** plus **`+8,192 B` (`8 KiB`) heap hysteresis headroom** to prevent oscillation.

```mermaid
stateDiagram-v2
    [*] --> NORMAL
    NORMAL --> ELEVATED : freeHeap < 64 KiB OR largestBlock < 32 KiB OR datafs >= 75%
    ELEVATED --> HIGH : freeHeap < 44 KiB OR largestBlock < 20 KiB OR datafs >= 85%
    HIGH --> CRITICAL : freeHeap < 28 KiB OR largestBlock < 12 KiB OR datafs >= 95%
    NORMAL --> HIGH : sudden drop below 44 KiB / 20 KiB
    NORMAL --> CRITICAL : sudden drop below 28 KiB / 12 KiB
    ELEVATED --> CRITICAL : sudden drop below 28 KiB / 12 KiB

    CRITICAL --> HIGH : 3 consecutive samples >= 36 KiB & block >= 16 KiB
    HIGH --> ELEVATED : 3 consecutive samples >= 52 KiB & block >= 24 KiB
    ELEVATED --> NORMAL : 3 consecutive samples >= 72 KiB & block >= 36 KiB & datafs < 70%
```

## 2. Deterministic Admission & Shedding Policy

| Pressure State | New WebSocket Clients | Telemetry Cadence | History Page Cap | Historical Exports (`/export/*`) | Background Prediction Training | Core 1 Safety & Pump Control |
|---|---|---|---|---|---|---|
| `NORMAL` | Full (`4` max) | `1x` (1 Hz) | `100%` of requested limit | Allowed | Allowed | **Full Priority (Untouched)** |
| `ELEVATED` | Capped (`<= 2` new) | `2x` interval | Capped (`<= 50`) | Allowed | Allowed | **Full Priority (Untouched)** |
| `HIGH` | Rejected | `4x` interval | Capped (`<= 20`) | **Rejected (`503 RESOURCE_RESTRICTED`)** | Deferred | **Full Priority (Untouched)** |
| `CRITICAL` | Rejected | `4x` interval | Capped (`<= 10`) | **Rejected (`503 RESOURCE_RESTRICTED`)** | Deferred | **Full Priority (Untouched)** |

## 3. Non-Negotiable Safety Guarantee

Under `PRESSURE_CRITICAL`:
- `SafetyManager` interlocks (overflow, dry-run, electrical fault, max runtime, E-stop) remain 100% active on Core 1.
- `PumpController` stop and emergency-stop paths remain 100% active and never allocate heap.
- Physical buttons and GLCD fault indicators remain operational.
- Automated pressure transitions are verified by `test/test_phase14_integration_and_resources/test_phase14_integration_and_resources.cpp`.
