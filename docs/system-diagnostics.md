# TankView 2.0 — System Diagnostics & Resource Monitoring UI (Phase 14)

## 1. REST Diagnostics Endpoints

All Phase 14 diagnostics endpoints are documented in `docs/api/openapi.yaml` and verified by `scripts/test_api_contract.sh` (`30` total routes):

| Method & Path | Role | Purpose |
|---|---|---|
| `GET /api/v1/system/resources` | `viewer`+ | Returns confirmed hardware specs (`4 MiB` Flash, `0 B` PSRAM, chip model/rev/cores/MHz), live heap/min-heap/largest-block/fragmentation, `app0` sketch/free flash, `datafs` & `webui` utilization, `ResourcePressureState`, active admission flags, compile-time `feature_config.h` flags, and `SystemReadinessState`. |
| `GET /api/v1/system/profile` | `viewer`+ | Returns current `OperatingProfile`, available/unavailable profiles, and `autoStartsPumpOnChange: false`. |
| `PUT /api/v1/system/profile` | `admin` + CSRF | Switches between supported profiles (`STANDALONE`, `LOCAL_WEB`); rejects `MOBILE`, `CONNECTED`, `FULL` with `HTTP 501 PROFILE_UNAVAILABLE`. |
| `GET /api/v1/system/health` | `viewer`+ | Extended with `readinessState` and `resourcePressure` summary fields for Overview banner visibility. |

## 2. Embedded Dashboard Diagnostics Page (`#/diagnostics`)

- Implemented in `dashboard/src/pages/DiagnosticsPage.tsx` as a **lazy-loaded route chunk (`2.93 KiB` gzipped)** — zero load-time penalty on the Overview dashboard (`i-*.js.gz` shrank from `48.56 KiB -> 47.94 KiB`).
- Displays:
  - Hardware & memory envelope (`4 MiB` Flash, `0 B` PSRAM, chip info, `app0` Flash usage bar)
  - Live internal DRAM metrics (`Free Heap`, `Minimum Free Heap`, `Largest Contiguous Block`, `Fragmentation %`)
  - `ResourcePressureState` badge & active admission-control toggles (WS limit, export status, training gate, cadence multiplier)
  - `SystemReadinessState` & 13-stage startup milestone badge
  - Admin-only `OperatingProfile` selector (with clear disabled/unavailable indicators for future Phase 15/19 profiles)
  - Active compile-time feature flag pills (`include/feature_config.h`)

## 3. Serial Diagnostics Summary (`[RES]`)

On ESP32 hardware, `networkTaskStep` emits a compact periodic `[RES]` Serial line (`heap`, `minHeap`, `largestBlock`, `frag%`, `pressure`, `readiness`, `profile`, `wsClients`) for zero-network bench profiling.

## 4. Phase 16 Predictive Maintenance & Advanced Fault Diagnostics

Phase 16 extends diagnostics with `lib/Diagnostics/PredictiveMaintenanceEngine` (running inside existing Core 0 `PredictionTask` with zero new FreeRTOS tasks), 10 `/api/v1/diagnostics/*` and `/api/v1/maintenance/*` REST endpoints (`lib/WebServer/ApiDiagnosticsRoutes.cpp`), BLE diagnostics frames, GLCD `MAINTENANCE_STATUS` view, and the lazy-loaded `#/maintenance` dashboard page (`dashboard/src/pages/MaintenancePage.tsx`). See [predictive-maintenance.md](predictive-maintenance.md) for architecture, capability honesty rules, and thresholds.
