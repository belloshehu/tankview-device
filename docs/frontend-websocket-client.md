# TankView 2.0 — Frontend WebSocket Client & Telemetry Synchronization

**Implementations:** [websocketService.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/services/websocketService.ts), [telemetryStore.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/stores/telemetryStore.ts), [connectionStore.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/stores/connectionStore.ts)

---

## 1. WebSocket Reconnection & Synchronization Flow

```mermaid
sequenceDiagram
    autonumber
    participant UI as WebSocketService
    participant Store as telemetryStore & connectionStore
    participant ESP as ESP32 /ws/v1

    UI->>ESP: Open single shared socket (wss:// or ws:// matching page origin)
    ESP-->>UI: 101 Switching Protocols
    UI->>Store: setConnectionStatus(CONNECTED)
    UI->>ESP: {"action":"subscribe","topics":[role-filtered topics]}

    loop Live Telemetry Stream
        ESP-->>UI: WsEnvelope {version, type, topic, sequence, bootId, data}
        UI->>Store: applyWsEnvelope(frame)
        alt bootId changed OR sequence gap OR configuration.changed
            Store-->>UI: requiresResync = true
            UI->>ESP: REST hydrateDashboardTelemetry() full snapshot resync
        end
    end

    alt Socket closes with 1008 / 4401 / 4403
        UI->>Store: setConnectionStatus(SESSION_EXPIRED) + wipe stores
    else Unexpected network drop
        UI->>Store: setConnectionStatus(RECONNECTING)
        Note over UI: Exponential backoff + jitter: 1s, 2s, 4s, 8s, 15s, 30s
        UI->>ESP: Reconnect & re-subscribe
    end
```

---

## 2. Telemetry State Flow & Store Architecture

```mermaid
flowchart LR
    REST["REST Hydration\n(/sensors, /pump, /safety,\n/predictions, /network, /system)"] --> TelStore
    WS["Single /ws/v1 Socket\n(WsEnvelope frames)"] --> TelStore

    subgraph TelStore["telemetryStore.ts (Fine-Grained Preact Signals)"]
        S1["sensorStatus"]
        S2["pumpStatus"]
        S3["safetyStatus + activeFaults"]
        S4["predictionSummary"]
        S5["networkStatus + systemHealth + systemTasks + storageStatus"]
    end

    TelStore --> Conn["connectionStore.ts\n15s Staleness Watchdog"]
    WS --> Cmd["commandStore.ts\ncommand.result updates"]

    S1 --> Overview["Overview / Monitoring"]
    S2 --> Pump["PumpPage / Overview"]
    S3 --> Safety["SafetyPage / Alert Banners"]
    S4 --> Pred["PredictionsPage / Overview"]
    S5 --> Diag["DiagnosticsPage"]
```

---

## 3. Protocol & Resource Safeguards

1. **Single Shared Connection**: Only one WebSocket connection is maintained per browser tab so the ESP32 `WebSocketManager` (capped at 4 concurrent clients in firmware) is never exhausted.
2. **Zero Protocol Downgrade & Zero URL Secrets**: Uses `wss:` automatically when served over `https:`, `ws:` when served over `http:`, and relies strictly on the browser's `HttpOnly` cookie (never passing credentials in query strings).
3. **15-Second Staleness Watchdog**: A lightweight 1 Hz timer compares `Date.now() - lastDataReceivedAtMs` against `STALE_THRESHOLD_MS` (`15,000 ms`) and transitions `ConnectionIndicator` to `STALE_DATA` if frames stop arriving.
