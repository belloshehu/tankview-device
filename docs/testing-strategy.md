# TankView 2.0 — Testing & Verification Strategy

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 10 Active (45 Native Unity Suites / 159 Test Cases Passing)

---

## 1. Four-Tier Verification Discipline

Per [AGENTS.md](../AGENTS.md), every verification claim MUST distinguish between four independent tiers:
1. **Tier 1 — Host Native Unit Tests (`pio test -e native -v`)**: Deterministic C++11 Unity tests running against `MockBoardHal`, `MockGraphicalDisplay`, and `TankSensorSimulator` with `-Wall -Wextra`.
2. **Tier 2 — Target Cross-Compilation (`pio run -e esp32dev`)**: Verifies full ESP32 Arduino-ESP32 `2.0.17` + U8g2 `2.36.18` compilation, linkage, static assertions, and RAM/Flash resource budgets.
3. **Tier 3 — Simulated Hardware-in-the-Loop / Dashboard Mocks**: Exercises multi-step scenarios (filling, draining, sensor faults, failovers, GLCD rendering) without physical hardware.
4. **Tier 4 — Physical Bench Hardware Validation (Phase 18 / Approved Bench Runs)**: Requires explicit user approval before running `pio run -t upload` / `uploadfs` and physically verifies electrical levels, ST7567 I2C, HX710B readings, reed voltages, float switch polarity, and relay boot-OFF waveforms.

---

## 2. Active Firmware Unity Test Suites (`[env:native]`)

| Test Suite | Test Cases | Key Coverage |
|---|---:|---|
| `test_phase2_hal` | 8 | Confirmed board pins, bus isolation, MockGraphicalDisplay, I2C error recovery, <= 5 FPS scheduling, optional LCD failure isolation, Pump OFF lock, `ButtonManager` |
| `test_tank_geometry` | 5 | Unconfigured volume unavailable, vertical cylinder, rectangular, horizontal cylinder circular segment (depth % vs volume %), custom lookup interpolation & validation |
| `test_sensor_calibration` | 4 | Reed divider $R = f(V)$ + div-by-zero guard, increasing/decreasing table validation, overlap/ordering/unreachable rejection, HX710B 2-point zero/span, $h = P/(\rho g)$, direct depth table |
| `test_float_sensor` | 2 | NO/NC polarity, active HIGH/LOW, GPIO39 floating mode, debouncing, bounded binary intervals (no invented %), chattering fault |
| `test_reed_sensor` | 3 | Uncalibrated raw ADC/V/R + `CALIBRATION_REQUIRED`, decreasing resistance + hysteresis + debounce, endpoint short-circuit non-false-positive vs. distinguishable open-circuit fault |
| `test_pressure_sensor` | 3 | Non-blocking `isDataReady()`, uncalibrated raw 24-bit ADC, HX710B mode selection, stable constant pressure stays `HEALTHY`, DRDY timeout, 24-bit saturation, out-of-range without clamping |
| `test_sensor_health` | 2 | Delayed fault confirmation (`3` failures), recovery hysteresis (`3` valid samples), `CALIBRATION_REQUIRED`, `STALE` transition |
| `test_sensor_consistency` | 3 | Continuous/discrete/binary cross-checks, unresolved 2-sensor tie, 3-sensor culprit identification, stale exclusion |
| `test_sensor_manager` | 3 | Sensorless `UNKNOWN` level & `predictiveFallbackEvaluated=false`, unsupported sensor rejection, primary->secondary->threshold failover, `SIMULATED` rejection unless explicitly allowed, pump relay remains OFF |
| `test_sensor_simulation` | 2 | Filling, draining, gradual pressure bias disagreement + culprit ID, `Phase3SensorDemoScreen` GLCD rendering (sensorless/uncalibrated/float-only), rate-limited `SensorSerialDiagnostics` |
| `test_config_persistence` | 3 | Factory default `FLOAT_SWITCH` load, CRC32 corruption & schema version mismatch safe recovery, calibration preservation across sensor swaps, redundant write avoidance |
| `test_sensor_config_service` | 2 | Transactional 15-step safe sensor switching (stops running pump cleanly, rejects duplicates & unsupported future sensors, rolls back on persistence failure), `factoryReset()` |
| `test_pump_state_machine` | 2 | Deterministic FSM transitions, anti-short-cycle `COOLDOWN`, max runtime & bounded manual duration enforcement, priority `PumpCommandQueue` arbitration, emergency stop lockout & authorized `RESET_FAULT`, `PumpSessionRecord` `learningEligible` & rollover-safe timing |
| `test_pump_sensor_strategies` | 3 | Float switch (`CABLE_HYSTERESIS`, `FIXED_HIGH_LEVEL`, `FIXED_LOW_LEVEL`, `SUPPLEMENTARY` without invented %), conservative reed interval thresholds & unresolvable step rejection, calibrated pressure continuous control, sensorless safe stop, uncalibrated/stale/disagreement stop |
| `test_glcd_menu_and_safety` | 2 | `ProductionSafetyAuthorizer` blocking physical relay & simulated data, `SimulationSafetyAuthorizer` refusing `isPhysicalRelay == true`, GLCD `MenuManager` sensor selection w/ confirmation (`Cancel` default), context-sensitive `PUMP_SETTINGS` hiding % thresholds for float, `CHORD_SW1_SW2` priority software stop, non-blocking `IndicatorController` |
| `test_fault_manager` | 4 | 10-category fault classification, decoupled severity/confidence, deduplication (first & last timestamps), confirmation/recovery counts, critical immediate bypass, ack never clears active fault, non-weakening critical policy, rate-limited event log, auto-retry disabled by default |
| `test_safety_manager_core` | 3 | Production default-deny (`PRODUCTION_RELAY_PROHIBITED`), simulation vs. physical relay barrier, simulated-source rejection, immediate emergency shutdown priority & software latency, lockout preservation across sensor switches, controlled `RECOVERY_PENDING` reset (never auto-starts), predictive interface disabled |
| `test_safety_sensors_and_filling` | 5 | Abnormal filling (`WATER_LEVEL_NOT_INCREASING`, `SUSPECTED`, not dry run), dry-run HW `UNAVAILABLE`, high-level float overriding lower pressure (`OVERFLOW_RISK_HIGH_LEVEL`), float max runtime (`FLOAT_RUNTIME_EXCEEDED`), contactor feedback `NOT_AVAILABLE` & welded relay mismatch when HW present, secondary fallback `DEGRADED` runtime cap, sensorless inhibit, reed invalid resistance, 2-sensor disagreement lockout |
| `test_system_health_and_reset` | 3 | Brownout `UNEXPECTED_RESET` + cooldown vs. watchdog `WATCHDOG_RESET` lockout, loop deadline overrun stopping watchdog feeds + `LOCKOUT`, low-heap warning/critical, config CRC corruption & storage failure faulting |
| `test_safety_glcd_and_indicators` | 2 | Critical fault alert screen preempting `HOME`, inspecting `ACTIVE_FAULTS` & `FAULT_DETAIL` without clearing, ack & buzzer mute preserving Red steady LED and lockout, confirmed fault reset (`Cancel` default), priority LED/buzzer arbitration |
| `test_storage_config_and_migration` | 4 | Factory-default float config, dual-slot A/B atomic writes & power-loss backup slot recovery, independent Float/Reed/Pressure calibration persistence & revisioning without loss on swap, legacy Phase 4/5 `v1 -> v2` migration preserving user sensor, unsupported future schema handling, selective vs. non-safety factory reset preserving critical lockouts |
| `test_historical_repositories` | 3 | Portable little-endian binary framing + CRC32 integrity, pumping session persistence & idempotent deduplication, water-level periodic + delta + event triggers, float transition history (no invented `%`), pump-OFF consumption observations (liters only with valid `TankModel`), fault & safety event history, segment rotation & retention priority |
| `test_power_loss_and_recovery` | 4 | Durable NVS `ActiveSessionMarker`, failed required marker write blocking activation, boot-time interrupted session recovery (relay OFF, `INCOMPLETE`, non-learning), power loss between finalization & marker clear (zero duplicates), partial-write / corrupted tail repair preserving valid records, persistent critical lockout surviving reboot & conservative lockout on corrupted safety metadata, filesystem mount failure without auto-formatting |
| `test_time_stats_and_learning_repo` | 4 | `TimeService` persisted `bootId` separation, rollover-safe monotonic timing, unsynchronized wall clock, calendar aggregation rejected when unsynced & allowed when synced, boot-relative/session aggregation, `OperationalStatistics` & periodic NVS checkpointing, `DataQuality` & timing vs. volumetric learning eligibility, `LearningDataRepository` paginated queries & strict `SIMULATED` exclusion |
| `test_storage_safety_and_glcd` | 3 | `STORAGE_FULL`, write failure, queue exhaustion (critical metadata preserved while non-critical periodic records dropped), emergency shutdown completely isolated from pending storage I/O, GLCD `Statistics` & `Storage Diagnostics` rendering (no calendar labels when unsynced), predictive mode disabled & production relay lock retained |
| `test_learning_models` | 4 | Cold-start lifecycle (`UNTRAINED -> READY`), session grouping, MAD outlier rejection vs. 3-cycle sustained drift detection, config/sensor invalidation, continuous pressure & interval reed net filling rates, first-class float learning (zero fabricated `%`/liters & role restrictions), diurnal `24h×2` consumption buckets & unsynced wall-clock fallback |
| `test_estimation_and_evaluation` | 4 | Water-balance level estimation, uncertainty growth & honest `UNKNOWN` transition, sensor recovery reconciliation (physical precedence & residual tracking), time-to-full & time-to-refill intervals & rejections, confidence categories, chronological walk-forward simulation accuracy (Float, Reed, Pressure, Pump Degradation) |
| `test_model_persistence_and_recovery` | 4 | Dual-slot A/B model checkpointing & boot recovery, power-outage water-level invalidation (preserving compatible duration models), corrupted slot backup recovery, config/calibration/sensor incompatibility invalidation, clean model reset |
| `test_multicore_ipc_and_diagnostics` | 4 | Versioned immutable `ControlStateSnapshot` exchange, non-blocking queue overflow tracking, automatic rejection of expired & outdated-revision recommendations, lock contention unable to block emergency shutdown, 4-task core affinity & priority hierarchy, deadline violation & watchdog tracking, graceful task-init failure fallback |
| `test_predictive_safety_and_glcd` | 4 | Production `SIMULATED` data exclusion, physical predictive pumping disabled, `SafetyManager` rejecting expired/high-uncertainty/missing-HW/high-level/lockout/physical proposals, sensor failure fallback pipeline, GLCD `Predictive AI` & `Pred Details` (`PhysPred:OFF`, float timing honesty) & `Cancel`-default confirmed model reset |
| `test_wifi_manager_and_states` | 4 | First-boot unprovisioned state, MAC-derived device identity & RFC-1123 hostname validation, mDNS start & `-2` conflict fallback, all 4 modes (`DISABLED`, `STATION`, `ACCESS_POINT`, `AP_STATION`), connect/auth-fail (`AUTH_FAILED` halts blind retries)/timeout/DHCP failure, bounded exponential backoff (`5..300 s`), rate-limited async scan & caching, dual-slot A/B `NetworkConfigStore` CRC32 corruption recovery |
| `test_provisioning_and_captive_portal` | 4 | 12-step provisioning workflow with per-device 10-char CSPRNG WPA2 password & `15 s` grace exit, verify-before-commit preserving previous working credentials on failed test connect (draining stale STA events), token auth / rate limiting (`<= 10/min`) / malformed payload rejection / inactivity timeout, captive portal HTML & status JSON zero-password guarantee + strict endpoint allowlist rejecting `/api/pump/*` & `/api/relay/*` |
| `test_ntp_time_and_prediction_sync` | 4 | Async NTP sync success, implausible epoch (`< 2024`) rejection, timeout/failure retry backoff, UTC + configurable `timezoneOffsetMinutes`, same-boot retroactive timestamp reconstruction vs. strict cross-boot refusal, `PredictionEngine` activating `24h×2` consumption buckets on NTP sync while preserving offline learning, monotonic safety timers unaffected by wall-clock jumps |
| `test_multicore_network_ipc` | 4 | 5-task FreeRTOS allocation (`Network` Core 0 Prio `2`, `ControlSafety` Core 1 Prio `4`), copy-only `NetworkTelemetrySnapshot` round-trip, `NetworkCommandQueue` (`8`) & `NetworkEventQueue` (`16`) overflow tracking without blocking, heavy network activity unable to delay Core 1 control/emergency shutdown |
| `test_network_safety_and_glcd` | 4 | Wi-Fi failures unable to trigger critical pump fault or bypass safety, selective network-only reset preserving configured primary sensor (`PRESSURE_HX710`) & active critical safety lockout, raw byte-level scan verifying zero passwords in `NetworkTelemetrySnapshot`, GLCD `Connectivity` menu (`Status`, exclusive `Provisioning Active` AP password display, `Time Sync`, `Cancel`-default `Reset Network`), physical relay strictly OFF |
| `test_rest_api_core_and_device` | 4 | `/device`, `/capabilities`, `/status`, `/sensors/*`, `/calibration/*` bounded session lifecycle, JSON validation (`NaN`/`Infinity` rejection), float-switch null percentage truthfulness |
| `test_command_gateway_and_pump_api` | 4 | `CommandGateway` E-stop/stop priority preemption, 60 s dedup (`409`), expiry, optimistic `configurationRevision` conflict (`409`), `SafetyManager` non-bypass |
| `test_history_stats_prediction_network_api` | 4 | Cursor-paginated `/history/*`, unsynced calendar stats rejection, float no-fabricated-volume, redacted `/network/config`, non-fabricated `/system/*` CPU metrics |
| `test_websocket_and_telemetry_service` | 4 | `/ws/v1` auth handshake, 16-topic subscriptions, coalesced `TelemetryPublishMask`, backpressure slow-client eviction, sequence gap resync notice |
| `test_api_security_static_and_multicore` | 4 | Path traversal (`..`) blocking (`403`), transparent `.gz` static resolution, `WebServerManager` port-80 mutual exclusion with `CaptivePortal`, API rate limiting |
| `test_auth_hashing_and_credentials` | 4 | RFC 6070 PBKDF2-HMAC-SHA256 KAT vectors (`c=1,2,4096`), unique 128-bit salts, `>= 10,000` prod iteration floor, NIST `15–64` char password policy, dual-slot A/B CRC32 persistence, backup recovery, corruption fail-closed (never reopens setup), `SERVICE_TECHNICIAN` reboot expiry |
| `test_rbac_and_user_management` | 3 | Complete 4-role × 22-permission matrix, REST API RBAC across all 4 roles, user CRUD, last active admin protection (`409`), role-change immediate revocation, strict `TransportSecurityManager` fail-closed `503 TRANSPORT_SECURITY_REQUIRED` without TLS |
| `test_sessions_csrf_and_rate_limiting` | 3 | RAM-only sessions, cookie vs bearer separation, NTP-jump-immune monotonic idle/absolute timeouts, password-change session rotation, CSRF + Origin enforcement (`403`), bounded 8-slot LRU `LoginRateLimiter` progressive cooldown (`15..300 s`, no permanent remote lockout), anti-enumeration identical errors |
| `test_physical_recovery_and_audit` | 3 | Operation-bound 6-char CSPRNG GLCD challenge (scope, TTL, single-use, max 3 attempts), offline password recovery preserving calibrations/history/lockouts, ownership transfer, redacted `SecurityAuditService` + anti-flood rate limiting, GLCD `Security` menu & `CRITICAL_FAULT_ALERT` priority |
| `test_auth_ws_multicore_and_safety` | 3 | WS single-use ticket anti-replay, per-topic RBAC, heartbeats not extending session idle timeout, live revocation disconnect, `CommandGateway::revalidatePendingAuthorizations()` rejecting revoked queued commands, Core 0 `AuthWorker` serialized PBKDF2 queue isolated from Core 1, authenticated `ADMIN` unable to bypass `SafetyManager`/relay lock |
| **Total** | **159** | **159 / 159 PASSED (`0` failures, `0` ignored)** |

---

## 3. Reusable Mock Simulation Scenarios (`lib/Sensors/mock/`)

`TankSensorSimulator` provides deterministic fixtures for Phase 3 and upcoming Phase 4 (`PumpController`) and Phase 7 (`PredictionEngine`) tests:
- Normal filling, normal draining, stable water level, noisy measurements
- Reed step transitions (both increasing and decreasing resistance tables)
- Float switch threshold crossings
- HX710B communication failure, 24-bit saturation, sensor disconnection & recovery
- Multi-sensor disagreement, missing calibration, sensorless mode, primary-to-secondary failover


---

## Phase 11 Addendum — Frontend Automated Verification (`dashboard/tests/`)

- **Test Stack**: Vitest 3 + `@testing-library/preact` + `happy-dom` (`5` test suites, `27` automated tests, `0` failures).
- **Coverage**: Login, rate-limiting (`429 Retry-After`), first-time GLCD setup (`MOCK99`), offline password recovery, `503 TRANSPORT_SECURITY_REQUIRED` fail-closed handling, logout hygiene (zero secrets in `localStorage`), hash routing & RBAC guards (`VIEWER` vs `ADMINISTRATOR`), REST error normalization & `CommandService` non-optimistic tracking, WebSocket `bootId`/sequence gap resync & 15 s staleness watchdog, float switch & pump verification honesty, Light/Dark/System `<meta name="color-scheme">` theme sync, and accessible native `<dialog>` primitives.
- **Static & Build Gates**: `npm run typecheck` (`tsc --noEmit`, `strict: true`), `npm run lint` (ESLint 9, zero warnings), `node scripts/build_dashboard.mjs` (offline zero-CDN + zero-mock audit + `320 KiB` hard LittleFS budget check), and `pio run -t buildfs -e esp32dev` (image build verification only). See [frontend-testing-strategy.md](frontend-testing-strategy.md).


---

## Phase 12 Addendum — Real-Time Monitoring & Visualization Verification (`dashboard/tests/`)

- **Expanded Vitest Suite**: `8/8` test suites, **`40/40` tests PASS** (`1.59 s`, `0` failures) covering `AnimatedTank` states & non-linear `HORIZONTAL_CYLINDER` geometry (`Depth 35.0% ≠ Vol 31.2%`), discrete calibrated `RESISTIVE_REED` steps/bounds, WCAG 2.2.2 Pause/Resume Animations, `WaterFlowPipe` unverified-flow disclosure, bounded `durationSec` manual start confirmation & disabled `PREDICTIVE` mode, immediate authorized Stop, lockout fault ack/reset, prediction states (`COLLECTING_DATA` / `READY` / wide-uncertainty `UNKNOWN`), live chart duplicate/out-of-order rejection, `> 60 s` gap breaks, revision/reboot buffer resets, and `FloatTransitionTimeline`. See [frontend-testing.md](frontend-testing.md).
