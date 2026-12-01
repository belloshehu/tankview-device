# TankView 2.0 — Frontend Development Workflow & Mock Simulator

**Config:** [vite.config.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/vite.config.ts), [mockBackend.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/mocks/mockBackend.ts), [scenarios.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/mocks/scenarios.ts)

---

## 1. Local Development Modes

| Command (from `dashboard/`) | Mode | Target Backend |
|---|---|---|
| `npm run dev` | Offline Mock Mode (`VITE_MOCK_MODE=true`) | In-browser deterministic `mockBackend` + floating `MockDevToolbar` |
| `npm run dev:device` | Live ESP32 Proxy Mode (`VITE_MOCK_MODE=false`) | Proxies `/api` and `/ws` to `VITE_API_TARGET` (default `https://tankview.local`) |
| `npm run typecheck` | Strict TS check | `tsc --noEmit` (`strict: true`) |
| `npm run lint` | ESLint 9 + TypeScript ESLint | `eslint src tests` |
| `npm run test` | Vitest + Testing Library + happy-dom | Automated unit/component/security suite |
| `npm run build:esp32` | Production LittleFS Pipeline | Calls `node ../scripts/build_dashboard.mjs` |

---

## 2. Supported Offline Development Scenarios (12 Scenarios)

1. `float_default`: Factory-default binary float switch (`waterLevelPct: null`, `floatSwitchState: BELOW_THRESHOLD`)
2. `reed_calibrated`: Calibrated resistive reed ladder (`74.0%`, `1480 L`, `±4.5%`)
3. `pressure_calibrated`: Calibrated HX710B hydrostatic pressure sensor (`86.2%`, `1724 L`, `±1.5%`)
4. `sensor_failure`: Primary sensor faulty + `RESTRICTED` safety state + active `SENS_HX710_TIMEOUT` fault
5. `sensorless_advisory`: Primary sensor degraded + advisory virtual level (`58.0%`, `48%–68%` band)
6. `pump_running_sim`: Simulated running session showing `Commanded Relay: ON` vs `Verified Physical: UNKNOWN`
7. `pump_lockout`: Latched critical `SAFE_OVERFLOW_INTERLOCK` blocking pump starts
8. `model_collecting`: Predictive model in `LEARNING` (`2/6` samples)
9. `model_ready`: Calibrated predictive model (`READY`, `HIGH` confidence, `89%`)
10. `session_expired`: Triggers `401 SESSION_EXPIRED` handling
11. `unauthorized_viewer`: Signs in as `VIEWER` to verify read-only navigation and `403 FORBIDDEN`
12. `device_disconnected`: Simulates local network / controller unreachable state

---

## 3. Production Exclusion Guarantee

When `VITE_MOCK_MODE=false` (or `mode === 'production'`), `stripDevMocksPlugin` in `vite.config.ts` removes all dynamic imports of `mockBackend` and `MockDevToolbar` prior to Rollup bundling, and `scripts/build_dashboard.mjs` audits every emitted file to guarantee **zero** mock chunks, **zero** dev credentials, and **zero** mock markers enter `dashboard/dist/` or `data/www/`.
