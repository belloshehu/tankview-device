# TankView 2.0 — Bounded BLE Historical Data Transfer (Phase 15)

`BleDataTransferManager` streams historical summaries incrementally using cursor pagination (`<= 24` records per request, `<= 4` compact records per notification chunk, single active transfer max) — **never loading `datafs` into RAM** and **never deleting historical records after transfer**.

```mermaid
sequenceDiagram
    participant App as Mobile App
    participant BLE as BleManager + BleDataTransferManager
    participant RES as BleResourcePolicy (ResourceManager)
    participant STOR as StorageManager (datafs)

    App->>BLE: Write CHR_HISTORY_CTRL (MSG_HISTORY_START_REQ, type, cursor=0, max=24)
    BLE->>RES: allowHistoryTransfer()
    alt Resource Pressure != NORMAL
        BLE-->>App: Indicate ERR_RESOURCE_RESTRICTED (Transfer Deferred)
    else Pressure NORMAL &amp; No Active Transfer
        loop 1 Chunk per NetworkTask tick (Priority 3 — below Commands &amp; Telemetry)
            BLE->>STOR: Read bounded summary slice
            BLE-->>App: Notify CHR_HISTORY_DATA (MSG_HISTORY_CHUNK_RSP, cursor, count)
        end
        BLE-->>App: Notify CHR_HISTORY_DATA (MSG_HISTORY_DONE_RSP, records preserved!)
    end
```

- **Priority Protection**: Historical chunks run at `PRIO_HISTORY` (tier 3) behind commands/safety (`tier 0`), config (`tier 1`), and live telemetry (`tier 2`), ensuring history transfers never starve live monitoring or emergency stops.
- **Cancellation & Timeout**: Automatically cancelled on client `MSG_HISTORY_CANCEL_REQ`, disconnect, `30 s` inactivity timeout, or `ResourceManager` pressure escalation.
