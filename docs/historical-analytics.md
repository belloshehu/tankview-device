# TankView 2.0 — Historical Analytics Architecture (Phase 13)

## 1. Purpose & Bounded Memory Principles

The TankView 2.0 Historical Analytics subsystem provides operators and administrators with bounded, truthful visibility into water-level history, pumping sessions, filling durations, pump-OFF net tank depletion, and estimated pump energy — all served directly from the ESP32 (`Core 0`) without external databases or cloud services.

### Non-Negotiable Constraints
- **Bounded Chunk Streaming**: `ApiRouter::handleGetAnalyticsSummary` and `ApiRouter::handleGetHistory` read at most `5` records at a time into a fixed-size stack/member buffer (`histChunk_[5]`) and scan at most `50` sessions / `30` consumption observations per summary request. Full LittleFS logs are never loaded into RAM.
- **Zero Core 1 Interference**: All analytics aggregation and paginated reads run exclusively on `Core 0` inside the HTTP handler context; `Core 1` safety supervision and pump state machine execution remain completely isolated.
- **Wall-Clock Honesty**: When `TimeService::hasValidWallClock()` is false (`UNSYNCHRONIZED`), calendar windows (`daily`, `weekly`, `monthly`) are disabled and records display `bootId` and monotonic `sequence` numbers with `timestamp: null`.
- **Sensor Capability Honesty**: For factory-default `FLOAT_SWITCH` installations, continuous water-level percentage/volume curves and volumetric depletion liters are never fabricated; the UI renders binary float transition timelines and marks volumetric depletion as unavailable.

## 2. End-to-End Bounded Analytics Data Flow

```mermaid
flowchart LR
    LFS["LittleFS datafs Logs (Sessions, Levels, Floats, Observations, Faults)"] --> SM["StorageManager (Core 0 Bounded 5-Record Chunks)"]
    SM --> API["ApiRouter /api/v1/analytics/summary & /api/v1/history/*"]
    EE["EnergyEstimator (Zero-Heap C++11)"] --> API
    API --> SVC["analyticsService.ts (Strict TS Client)"]
    SVC --> UI["Lazy-Loaded AnalyticsPage (Pure SVG Charts + Stacked DataTable)"]
```

## 3. API Endpoints
- `GET /api/v1/analytics/summary?window=recent|daily|weekly|monthly` (`PERM_STATISTICS_READ`)
- `GET /api/v1/history/sessions?limit=1..20&cursor=N` (`PERM_HISTORY_READ`)
- `GET /api/v1/history/levels?limit=1..20&cursor=N` (`PERM_HISTORY_READ`)
- `GET /api/v1/history/float-transitions?limit=1..20&cursor=N` (`PERM_HISTORY_READ`)
- `GET /api/v1/history/observations?limit=1..20&cursor=N` (`PERM_HISTORY_READ`)
- `GET /api/v1/history/faults?limit=1..20&cursor=N` (`PERM_SAFETY_READ`)

## 4. Visualization Strategy (`DEC-P13-02`)
All historical charts (`HistoricalLevelChart`, `FillingDurationChart`, `DepletionPatternChart`, `CalibrationPreviewChart`) are implemented as zero-dependency pure SVG components (`2.42 KiB` gzipped) loaded lazily with `AnalyticsPage` (`5.02 KiB` gzipped), eliminating Chart.js flash overhead (`~65–80 KiB` gzipped) while ensuring native accessibility (`role="img"`, `aria-label`, `<title>` tooltips) and zero external CDNs.
