# TankView 2.0 — Wi-Fi & BLE Coexistence Architecture and Resource Policy (Phase 15)

## 1. Radio & Memory Coexistence Discipline (`4 MiB` Flash / `0 B` PSRAM)

On standard dual-core ESP32 hardware without PSRAM, Wi-Fi and BLE share the single 2.4 GHz radio (via ESP-IDF hardware time-division coexistence) AND share the same `320 KiB` internal DRAM pool.

```mermaid
flowchart LR
    RM["ResourceManager<br/>(Free Heap, Min Heap, Largest Block)"] --> BP["BleResourcePolicy"]
    BP -->|"NORMAL"| N["BLE 1x Telemetry + History Allowed"]
    BP -->|"ELEVATED"| E["BLE 2x Interval + History Deferred"]
    BP -->|"HIGH"| H["BLE 4x Interval + No New Conn + No Diag"]
    BP -->|"CRITICAL"| C["Suspend BLE + Disconnect Client<br/>Core 1 Safety &amp; Pump 100% Untouched"]
```

## 2. Operating Profile Strategy

| Profile | Wi-Fi + Local Web | BLE (NimBLE) | Status in Phase 15 |
|---|---|---|---|
| `STANDALONE` | Off | Off | **Active & Supported** |
| `LOCAL_WEB` | Active | Idle / Optional | **Active & Supported** |
| `MOBILE` | Off / Provisioning-Only | **Active (Primary)** | **Active & Supported (Phase 15)** |
| `CONNECTED` | Active (Firebase Phase 19) | Off | Future (`501 PROFILE_UNAVAILABLE`) |
| `FULL` | Active + TLS + WS | Active concurrently | **Provisional (`501 PROFILE_UNAVAILABLE` until physical bench proof)** |

## 3. Runtime Shutdown Memory Note

Per Section 7: Calling `NimBLEDevice::deinit(true)` releases NimBLE host allocations, **not necessarily every byte of Bluetooth controller static/BSS allocation** unless the BT controller is never initialized (`ENABLE_BLE=0`). Physical on-device heap measurements across `BLE disabled -> initialized -> advertising -> connected -> coexistence -> deinit` remain **`[PENDING PHYSICAL HARDWARE]`** (see [ble-performance-benchmarks.md](ble-performance-benchmarks.md)).
