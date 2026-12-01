# TankView 2.0 — Phase 13 Frontend Automated Testing Report

**Runner:** Vitest 3 + `@testing-library/preact` + `happy-dom`  
**Total Verified Suites:** `11/11` suites, **`52/52` tests PASS** (`5.10 s`, `0` failures)

---

## 1. Suite Coverage Matrix

| Suite | Tests | Verified Scenarios |
|---|---:|---|
| [analytics-and-energy.test.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/tests/analytics-and-energy.test.tsx) | 4 | **Phase 13**: Bounded analytics summary & unsynced wall-clock notice; accessible tab switching & `PumpSessionDetailDialog`; Float Switch honesty (zero fabricated continuous curves); NGN energy & cost estimation with zero hardcoded tariff; bounded formula-safe CSV export |
| [calibration-wizards.test.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/tests/calibration-wizards.test.tsx) | 3 | **Phase 13**: Calibration start blocked when pump is `RUNNING`; HX710B wizard unstable sample rejection (`sampleSpread > 5000`), ascending point capture, firmware preview curve & confirmed commit; safe cancel preserving previous calibration |
| [settings-and-users.test.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/tests/settings-and-users.test.tsx) | 5 | **Phase 13**: Predictive diagnostics MAE/advisory notice & confirmed model reset; SafetyPage paginated Historical Fault Register & severity filter; Tank Geometry Horizontal Cylinder non-linear preview (`35%` depth -> `31.2%` vol) & save; Energy settings NGN save; RBAC users, Security Audit Log & sanitized Export-Only config backup (zero secrets) |
| [tank-visualization.test.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/tests/tank-visualization.test.tsx) | 4 | **Phase 12**: Empty/full/intermediate/unknown/faulty/offline `AnimatedTank`; non-linear `HORIZONTAL_CYLINDER`; calibrated `RESISTIVE_REED`; WCAG 2.2.2 Pause/Resume toggle |
| [pump-and-controls.test.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/tests/pump-and-controls.test.tsx) | 4 | **Phase 12**: Unverified inlet flow label; bounded manual start confirmation & disabled `PREDICTIVE` mode; immediate Stop button; lockout & fault acknowledge |
| [predictions-and-charts.test.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/tests/predictions-and-charts.test.tsx) | 4 | **Phase 12**: `COLLECTING_DATA`, `READY`, wide-uncertainty `UNKNOWN` fallback; duplicate/gap handling & `FloatTransitionTimeline` |
| [api-and-commands.test.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/tests/api-and-commands.test.ts) | 7 | **Phase 11–12**: `configRevision` sync, `403`, `422`, `409`, command tracking, `401`, `NETWORK_UNAVAILABLE` |
| [auth.test.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/tests/auth.test.tsx) | 7 | **Phase 11**: Login, zero `localStorage` secrets, `429`, logout, `503`, GLCD setup, recovery |
| [routing-rbac.test.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/tests/routing-rbac.test.tsx) | 4 | **Phase 11**: Unauthenticated redirect, `SETUP_REQUIRED`, `VIEWER` RBAC denial, `ADMINISTRATOR` access |
| [sensor-honesty-and-ui.test.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/tests/sensor-honesty-and-ui.test.tsx) | 7 | **Phase 11**: Float honesty, calibrated pressure, advisory estimates, Commanded vs Verified pump, Light/Dark theme, `ConfirmationDialog` |
| [websocket-and-telemetry.test.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/tests/websocket-and-telemetry.test.tsx) | 3 | **Phase 11**: WS frame application, sequence gap / `bootId` resync, 15 s staleness watchdog |

## 2. Static & Production Audit Gates
- `npm run typecheck` (`tsc --noEmit`, `strict: true`): **0 errors**
- `npm run lint` (`eslint src tests`): **0 errors, 0 warnings**
- `node scripts/build_dashboard.mjs`: **PASS** (0 external CDNs, 0 mock chunks, 0 dev secrets, **`88.17 KiB`** staged = `19.7%` of `448 KiB` `webui`, well under `320 KiB` hard cap)
