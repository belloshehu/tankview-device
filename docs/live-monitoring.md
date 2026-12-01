# TankView 2.0 — Real-Time Monitoring Architecture

**Pages:** [OverviewPage.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/pages/OverviewPage.tsx), [FeatureFoundations.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/pages/FeatureFoundations.tsx), [PumpPage.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/pages/PumpPage.tsx)

---

## 1. Live Telemetry Flow

```mermaid
flowchart LR
    Core1["ESP32 Core 1\nSensorManager / PumpController / SafetyManager"] -->|Atomic Snapshot| Core0["ESP32 Core 0\nTelemetryService + WebSocketManager"]
    Core0 -->|Initial REST Hydration| TelSvc["telemetryService.ts\n/config, /sensors/status, /pump/status,\n/safety/status, /faults, /predictions,\n/history/levels?limit=20"]
    Core0 -->|Single /ws/v1 Socket| WsSvc["websocketService.ts\nSequence & bootId Guard"]
    TelSvc --> Stores["Preact Signals Stores\ntelemetryStore · chartStore · connectionStore"]
    WsSvc --> Stores
    Stores --> Tank["AnimatedTank + Sensor View"]
    Stores --> Pump["PumpVisualization + WaterFlowPipe + Runtime"]
    Stores --> Pred["PredictiveSummaryCard + ETA / Refill"]
    Stores --> Chart["LiveWaterLevelChart / FloatTransitionTimeline"]
    Stores --> Safety["FaultAlertBanner + SafetySummary"]
```

---

## 2. Responsive Layout Strategy

- **Mobile (`320 px – 639 px`)**: Single-column prioritized flow — `FaultAlertBanner` -> `AnimatedTank` + `PumpVisualization` + `WaterFlowPipe` -> Active Sensor Panel -> `WaterMetrics` -> `PumpControlPanel` -> `SafetySummary` -> `PredictiveSummaryCard` -> Live Trend Chart, with zero horizontal overflow.
- **Desktop (`>= 1024 px`)**: 12-column Overview stage pairing the live Tank & Pump view (`5 cols`) beside the Sensor Detail & Water Metrics (`7 cols`), followed by paired Operational Controls + Safety and Predictive Summary + Live Trend rows.
- **WCAG 2.2.2 Motion Control**: Every operator has a direct keyboard-accessible **Pause Animations / Resume Animations** button in the Overview header alongside `Refresh`.
