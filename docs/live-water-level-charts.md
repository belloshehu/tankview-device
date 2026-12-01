# TankView 2.0 — Live Water-Level Charts & Float Timeline

**Implementations:** [LiveCharts.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/components/charts/LiveCharts.tsx), [chartStore.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/stores/chartStore.ts)

---

## 1. Lightweight SVG Rendering & Bounded Buffer (`DEC-P12-03`)

- **Zero Charting Library Overhead in Phase 12**: `LiveWaterLevelChart` and `FloatTransitionTimeline` are implemented in pure SVG + TypeScript (`~2.5 KiB` gzipped), preserving `webui` flash headroom for Phase 13 Chart.js historical analytics.
- **Bounded Ring Buffer**: Provisional limit `MAX_LIVE_CHART_SAMPLES = 180` samples (configurable within `120–300`). Seeded on login via bounded `GET /api/v1/history/levels?limit=20` (or `/api/v1/history/float-transitions?limit=20` for float-only installations) and updated incrementally from WebSocket frames.

## 2. Data Integrity & Honesty Safeguards

1. **No Interpolation Across Gaps**: Whenever a sequence gap, `> 60 s` missing-data outage, or `null` reading occurs, `LiveWaterLevelChart` splits the SVG `<path>` into separate segments rather than drawing a misleading line across the gap.
2. **Revision & Boot Isolation**: `ensureChartCompatibility()` automatically resets incompatible chart buffers whenever `bootId`, `configurationRevision`, `calibrationRevision`, or `primarySensor` changes.
3. **Duplicate & Out-of-Order Rejection**: Incoming points with `sequence <= last.sequence` or `timeMs < last.timeMs` are rejected cleanly.
4. **Sensor-Appropriate Rendering**: Solid path for calibrated pressure (`PRESSURE_HX710`), stepped path (`H`/`V`) for discrete reed ladders (`RESISTIVE_REED`), dashed violet path + shaded uncertainty polygon for advisory estimates, and `FloatTransitionTimeline` (no continuous curves) for `FLOAT_SWITCH`.
