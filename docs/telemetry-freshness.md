# TankView 2.0 — Telemetry Freshness, Connection Recovery & Device Restart

**Implementations:** [connectionStore.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/stores/connectionStore.ts), [websocketService.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/services/websocketService.ts), [authService.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/services/authService.ts)

---

## 1. Connection Recovery & Device Restart Flow

```mermaid
stateDiagram-v2
    [*] --> CONNECTED: Initial REST Hydration + /ws/v1 Open
    CONNECTED --> STALE_DATA: > 15s without fresh frame (animations paused)
    STALE_DATA --> CONNECTED: Fresh WS telemetry frame arrives
    CONNECTED --> RECONNECTING: Socket drops unexpectedly (backoff + jitter 1s..30s)
    RECONNECTING --> CONNECTED: Socket reopens + REST snapshot resync
    CONNECTED --> SESSION_EXPIRED: WS 1008/4401/4403 or HTTP 401 (wipe telemetry & charts)
    CONNECTED --> RESTART_RECOVERY: bootId changed in WS envelope
    RESTART_RECOVERY --> CONNECTED: Clear charts -> Revalidate auth -> Reload authoritative snapshots
```

---

## 2. Staleness, Disconnection & Reboot Rules

1. **15-Second Staleness Watchdog**: `connectionStore` ticks every `1 s`; if `Date.now() - lastDataReceivedAtMs > 15,000 ms`, `ConnectionIndicator` and `StaleDataIndicator` transition to `STALE_DATA` and `AnimatedTank` pauses live surface motion so stale snapshots never look live.
2. **Disconnected Safety**: When `DISCONNECTED`, manual pump start/stop/mode controls disable immediately, live tank/pump/flow animations stop, retained values are visibly labelled as retained, and no pump commands are queued offline for delayed delivery.
3. **Device Restart (`bootId` Change)**: `handleDeviceRestart()` clears incompatible `chartStore` and `telemetryStore` state, revalidates authentication via `initializeApplication()`, and reloads authoritative device, sensor, pump, safety, and prediction snapshots without restoring previous browser pump state.
