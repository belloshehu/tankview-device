# TankView 2.0 — Resource Exhaustion & Admission Control Testing (Phase 14)

## 1. Automated Verification Coverage

Implemented in `test/test_phase14_integration_and_resources/test_phase14_integration_and_resources.cpp` (host `native` Unity suite) and `dashboard/tests/diagnostics-and-resources.test.tsx` (Vitest):

| Test Scenario | Injected Condition | Verified Behavior | Result |
|---|---|---|---|
| Normal baseline | `freeHeap = 120 KiB`, `largestBlock = 64 KiB`, `datafs = 30%` | `PRESSURE_NORMAL`, `4` WS clients allowed, `1x` cadence, exports allowed, training allowed | **PASS** (Simulated) |
| Elevated pressure | `freeHeap = 56 KiB` (`< 64 KiB`) | Immediate transition to `PRESSURE_ELEVATED`, cadence `2x`, history page clamped `<= 50` | **PASS** (Simulated) |
| High pressure / Fragmentation | `freeHeap = 38 KiB` or `largestBlock = 16 KiB` | Immediate transition to `PRESSURE_HIGH`, `GET /api/v1/export/sessions` returns **`HTTP 503 RESOURCE_RESTRICTED`**, training deferred, new WS clients rejected | **PASS** (Simulated) |
| Critical pressure | `freeHeap = 22 KiB` (`< 28 KiB`) | `PRESSURE_CRITICAL`, history page clamped `<= 10`, exports rejected `503`, **Core 1 `SafetyManager` & `PumpController` stop/lockout 100% unaffected** | **PASS** (Simulated) |
| Hysteresis anti-flapping | Single recovery sample at `66 KiB` (`< +8 KiB` headroom) | Remains latched in higher pressure until **3 consecutive samples** clear threshold + `8 KiB` headroom | **PASS** (Simulated) |
| Unauthorized / Unsupported profile | `PUT /api/v1/system/profile` (`MOBILE`, `CONNECTED`, `FULL`) | Rejected deterministically with **`HTTP 501 PROFILE_UNAVAILABLE`**; `autoStartsPumpOnChange: false` | **PASS** (Simulated) |
| Dashboard pressure banner & controls | Mock `DiagnosticsPage` (`#/diagnostics`) | Displays physical `4 MiB / 0 B PSRAM` banner, live heap/block/fragmentation bars, pressure state badge, and admin profile switcher | **PASS** (Vitest) |

## 2. Pending Physical Bench Exhaustion Tests

On physical TankView V2 hardware (after user-approved flashing):
- Connect 4 concurrent WebSocket clients + simultaneous `/api/v1/history` + `/api/v1/export/*` stress bursts while recording `minimumFreeHeapBytes` and `largestFreeBlockBytes`.
- Verify zero watchdog resets (`esp_task_wdt`), zero panics/coredumps, and uninterrupted Core 1 `SafetyManager` responsiveness.
