# TankView 2.0 — Frontend Automated Testing Strategy

**Test Runner:** Vitest 3 + `@testing-library/preact` + `happy-dom`  
**Config:** [vitest.config.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/vitest.config.ts), [tests/setup.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/tests/setup.ts)

---

## 1. Automated Test Suite Matrix (5 Suites, 27 Tests)

| Test Suite | Tests | Verified Behaviors |
|---|---|---|
| [auth.test.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/tests/auth.test.tsx) | 7 | Valid login + zero `localStorage` credential leakage; invalid login + `429 Retry-After` rate limit; logout full store cleanup; `503 TRANSPORT_SECURITY_REQUIRED` fail-closed banner & disabled submit; first-time setup physical challenge (`MOCK99`); SetupPage NIST 15-char validation; offline recovery with operational data preservation |
| [routing-rbac.test.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/tests/routing-rbac.test.tsx) | 4 | Unauthenticated redirect to `/login` while allowing `/recovery`; `SETUP_REQUIRED` forced redirect to `/setup`; `VIEWER` denied `/diagnostics` & `/settings/users` + hidden sidebar items + `NotFoundPage`; `ADMINISTRATOR` access to all protected routes |
| [api-and-commands.test.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/tests/api-and-commands.test.ts) | 6 | `configRevision` sync from envelope `meta`; `403 FORBIDDEN` on unauthorized `POST /api/v1/pump/start`; `409 SAFETY_DENIED` on lockout; async `QUEUED` command tracking without optimistic pump running flip; `401 SESSION_EXPIRED` global cleanup; `NETWORK_UNAVAILABLE` error classification |
| [websocket-and-telemetry.test.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/tests/websocket-and-telemetry.test.tsx) | 3 | Live `sensor.measurement` & `pump.status` frame application; resync triggers on sequence gap, `bootId` change, and `configuration.changed`; 15-second staleness detection & `ConnectionIndicator` rendering |
| [sensor-honesty-and-ui.test.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/tests/sensor-honesty-and-ui.test.tsx) | 7 | Float switch honesty (zero invented `%`/`L`); calibrated pressure readout + `Measured` badge; sensorless advisory `Estimated` distinction; `PumpStatus` commanded relay vs verified physical state; `MeasurementValue` null -> `Unavailable` (never `0`); Light/Dark/System `<meta name="color-scheme">` + `localStorage` sync; native `ConfirmationDialog` behavior |

---

## 2. Static & Production Build Verification Gates

1. `npm run typecheck` (`tsc --noEmit` with `strict: true`, `noUncheckedIndexedAccess: true`, `noImplicitOverride: true`, `noUnusedLocals: true`)
2. `npm run lint` (`eslint src tests` — zero errors, zero warnings)
3. `node scripts/build_dashboard.mjs` (offline zero-CDN audit, zero-mock emission audit, level-9 gzip staging, 320 KiB hard budget check)
4. `bash scripts/test_api_contract.sh` (30 REST routes verified against `docs/api/openapi.yaml`)
5. **Physical Hardware Scope**: End-to-end live browser-to-ESP32 Wi-Fi TLS testing remains scheduled for Phase 18 physical hardware validation; all Phase 11 tests explicitly report host/Vitest/build verification scope.
