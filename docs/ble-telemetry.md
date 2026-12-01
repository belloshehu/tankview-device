# TankView 2.0 — BLE Telemetry & Subscription Protocol (Phase 15)

## 1. Subscription & Coalescing Architecture

```mermaid
sequenceDiagram
    participant App as Authorized Mobile Client
    participant BLE as BleManager + BleTelemetryAdapter
    participant TELE as TelemetryService (Copy-Only Snapshots)

    App->>BLE: Write CHR_SUB_CONTROL (MSG_SUB_UPDATE_REQ, mask=0x00FF)
    BLE-->>App: Indicate SUB_UPDATE_RSP (confirmed mask)
    BLE->>TELE: getSnapshot()
    BLE-->>App: Notify Immediate Authoritative Snapshot (MSG_TELEMETRY_LIVE)
    loop Core 0 NetworkTask tick()
        BLE->>TELE: Check snapshotRevision / faultCount / configRevision
        alt Fault or Config Revision Changed
            BLE-->>App: Indicate CHR_EVENT_INDICATE (Priority 0 — Immediate)
        else Interval Elapsed AND Snapshot Changed
            BLE-->>App: Notify CHR_TELEMETRY_NOTIFY (1s Live / 5s Pred / 15s Diag * PressureMult)
        end
    end
```

## 2. Measurement Honesty & Resource Pacing

- **No Fabricated Float Percentages**: When `FLOAT_SWITCH` is active (`isFloatOnly == true`), `waterLevelPct` is strictly encoded as `0xFFFF` (`null` in mobile client) and `waterVolumeLiters` as `0xFFFFFFFF` (`null`). Only authentic discrete float states (`LOW_NEEDS_FILL` / `HIGH_FULL` / `UNKNOWN`) are reported.
- **Explicit Source Tagging**: Every telemetry frame distinguishes `UNKNOWN (0)`, `MEASURED (1)`, `ESTIMATED (2)`, and `SIMULATED (3)`.
- **Pressure-Adaptive Cadence**: `BleResourcePolicy` multiplies intervals by `1x` (`NORMAL`), `2x` (`ELEVATED`), or `4x` (`HIGH`) and suppresses non-essential diagnostics telemetry under `HIGH`/`CRITICAL` pressure.
- **Safety Independence**: Local safety actions on Core 1 never wait for BLE delivery or indication acknowledgements.
