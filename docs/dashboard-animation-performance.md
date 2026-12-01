# TankView 2.0 — Dashboard Animation Performance & ESP32 Separation

**Implementations:** [monitoringUiStore.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/stores/monitoringUiStore.ts), [app.css](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/styles/app.css)

---

## 1. Browser vs. ESP32 Processing Separation

```mermaid
flowchart LR
    subgraph ESP32["ESP32 Controller (Deterministic Control + Compact JSON)"]
        C1["Core 1: SensorManager · PumpController · SafetyManager\n(Zero graphics, zero animation, zero HTML rendering)"]
        C0["Core 0: TelemetryService · WebSocketManager (~1–5s)\nStatic Gzipped Asset Streamer (55.79 KiB total)"]
    end

    subgraph Browser["Client Browser GPU/Compositor"]
        Vis["AnimatedTank SVG + PumpVisualization + WaterFlowPipe\n(CSS transform/opacity only, 60 fps compositor)"]
        Guard["monitoringUiStore.ts\nPause/Resume Button · visibilitychange · prefers-reduced-motion"]
        Charts["LiveWaterLevelChart & FloatTransitionTimeline\n(Pure SVG, 180-sample bounded ring buffer)"]
    end

    C1 --> C0
    C0 -- "Compact JSON /ws/v1" --> Vis & Charts
    Guard --> Vis
```

---

## 2. Performance & Accessibility Optimizations

1. **Compositor-Only Properties**: All live motion (`tv-wave-primary`, `tv-wave-secondary`, `tv-water-level-group`, `tv-impeller-active`, `tv-flow-dots-active`) animates exclusively `transform` and `opacity` — zero layout-triggering `height`/`top`/`left` keyframes and zero `requestAnimationFrame` loops.
2. **Opt-In Motion (`prefers-reduced-motion: no-preference`)**: Animations are declared strictly inside `@media (prefers-reduced-motion: no-preference)` so reduced-motion users receive crisp static graphics automatically.
3. **Tab-Visibility & User Pause Controls**: `monitoringUiStore` listens to `document.visibilitychange` and exposes a keyboard-accessible **Pause Animations / Resume Animations** button (WCAG 2.2.2) applying `.tv-anim-paused` (`animation-play-state: paused`) and stopping local runtime display ticks when hidden or paused.
4. **Zero ESP32 Telemetry Inflation**: Telemetry publication cadence remains unchanged (`1–5 s` coalesced intervals on Core 0); smooth water transitions are achieved purely by browser CSS transitions (`650 ms cubic-bezier`).
