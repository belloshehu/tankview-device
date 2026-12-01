# TankView 2.0 — Compile-Time Firmware Feature Profiles (`include/feature_config.h`)

## 1. Purpose

`include/feature_config.h` provides deterministic compile-time feature toggles so future phases (especially Phase 15 BLE and Phase 19 Firebase) can trade off optional Flash/DRAM footprints cleanly within the confirmed `4 MiB` Flash / `0 B` PSRAM hardware envelope without modifying core safety code.

## 2. Feature Flag Matrix

| Macro | Default (Phase 14) | Disabling Allowed? | Effect When `0` |
|---|---:|---|---|
| `TANKVIEW_ENABLE_SAFETY_CORE` | `1` | **NEVER** (compile-time `#error` if `0`) | Non-disableable safety interlocks |
| `TANKVIEW_ENABLE_PUMP_CONTROL` | `1` | **NEVER** (compile-time `#error` if `0`) | Non-disableable pump FSM |
| `ENABLE_WEB_SERVER` | `1` | Yes (for headless/BLE profiles) | Omits HTTP server routes |
| `ENABLE_WEBSOCKET` | `1` | Yes | Disables WebSocket hub |
| `ENABLE_HISTORICAL_ANALYTICS` | `1` | Yes | `/api/v1/analytics/summary` returns `HTTP 501 FEATURE_DISABLED` |
| `ENABLE_HISTORICAL_EXPORT` | `1` | Yes | `/api/v1/export/*` returns `HTTP 501 FEATURE_DISABLED` |
| `ENABLE_EXTENDED_DIAGNOSTICS` | `1` | Yes | Trims optional diagnostic metadata |
| `ENABLE_BLE` | `0` | Reserved (Phase 15) | NimBLE stack excluded in Phase 14 |
| `ENABLE_FIREBASE` | `0` | Reserved (Phase 19) | Outbound Firebase client excluded in Phase 14 |
| `ENABLE_OTA` | `0` | Reserved (Phase 17) | OTA receiver excluded in Phase 14 |

## 3. Runtime Introspection

`tankview::features::getCompileTimeFeatures()` exposes active compile-time flags in `GET /api/v1/system/resources` and `DiagnosticsPage` (`#/diagnostics`) so operators and test harnesses can verify the exact compiled feature profile.
