# TankView 2.0 — Animated Tank Visualization

**Implementation:** [AnimatedTank.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/components/tank/AnimatedTank.tsx), [app.css](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/styles/app.css)

---

## 1. Geometry-Aware Browser-Side SVG Design

`AnimatedTank` renders 100% client-side using SVG clip paths and compositor-only CSS transforms (`translateY` / `translateX`), adding zero ESP32 CPU or RAM overhead:

- **Supported Geometries** (sourced directly from ESP32 `GET /api/v1/config` `tank.geometry`):
  - `VERTICAL_CYLINDER` (rounded cylindrical vessel + top lid)
  - `RECTANGULAR` (flat-walled rectangular vessel)
  - `HORIZONTAL_CYLINDER` (pill-profile horizontal vessel where `waterDepthPct` and `waterVolumePct` diverge non-linearly)
  - `CUSTOM_LOOKUP_TABLE` / `UNCONFIGURED` (tapered custom/standard outline)
- **Physical Depth vs. Volume Independence**: The animated water height tracks backend `waterDepthPct` (never a competing frontend geometry formula), while displaying `waterVolumeLiters` and `waterVolumePct` independently whenever non-linear geometry causes `|waterVolumePct - waterDepthPct| >= 0.5%`.
- **Visual Source Distinction**:
  - `MEASURED`: solid primary water gradient (`--tv-primary`) with smooth dual-wave surface.
  - `ESTIMATED`: diagonal SVG hatch pattern + translucent `--tv-estimated` violet tint + dashed waterline.
  - `TankUncertaintyBand`: shaded `[minPct, maxPct]` band with dashed upper/lower lines.
  - `FLOAT_SWITCH`: neutral un-filled vessel with threshold line & float indicator (never fabricates `%` fill).
  - `UNKNOWN` / `FAULT` / `OFFLINE`: neutral vessel with explicit status badge.

---

## 2. Sensor-Specific Visualization Selection Flow

```mermaid
flowchart TD
    Snap["Active SensorStatusData\n+ PredictionSummaryData"] --> CheckConn{"Connected?"}
    CheckConn -->|No| Offline["AnimatedTank: OFFLINE\nAnimations paused"]
    CheckConn -->|Yes| CheckSrc{"activeMeasurementSource"}
    CheckSrc -->|FLOAT_SWITCH| FloatView["AnimatedTank (Threshold Marker)\n+ FloatSwitchVisualization\n+ FloatTransitionTimeline"]
    CheckSrc -->|RESISTIVE_REED| ReedCheck{"measurementValid?"}
    ReedCheck -->|Yes| ReedView["AnimatedTank (Step Depth + Bounds)\n+ ReedSensorVisualization\n+ Step LiveWaterLevelChart"]
    ReedCheck -->|No| Fallback
    CheckSrc -->|PRESSURE_HX710| PresCheck{"measurementValid?"}
    PresCheck -->|Yes| PresView["AnimatedTank (Continuous Depth + Vol)\n+ PressureSensorVisualization\n+ Continuous LiveWaterLevelChart"]
    PresCheck -->|No| Fallback
    CheckSrc -->|NONE| Fallback{"Advisory estimate valid\n& spread <= 45%?"}
    Fallback -->|Yes| EstView["AnimatedTank (Hatched Estimated + Band)\n+ PredictiveTankVisualization"]
    Fallback -->|No| UnkView["AnimatedTank (Neutral UNKNOWN)\n+ PredictiveTankVisualization (UNKNOWN)"]
```
