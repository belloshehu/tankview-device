# TankView 2.0 — Development Roadmap (Phases 1–20)

**Organization**: Sightek Nigeria Limited  
**Baseline Platform**: PlatformIO + `esp32dev` + Arduino-ESP32 `2.0.17` (ESP-IDF `4.4.7`)

Each phase is structured as an atomic, verifiable engineering milestone. Firmware MUST remain buildable (`pio run`) after every firmware phase, and all phase exit criteria MUST be verified before advancing.

---

## Roadmap Overview

| Phase | Title | Primary Domain | Key Approval / Blocking Gates |
|---|---|---|---|
| **1** | Existing project inspection and architecture | Architecture & Docs | Baseline inspection (Completed) |
| **2** | Hardware abstraction layer | Firmware (`include/`, `lib/Board/`) | `DEC-HW-03` (Schematic/GPIOs), `DEC-DEV-01` (`[env:native]`) |
| **3** | Universal sensor management | Firmware (`lib/Sensors/`, `lib/SensorManager/`) | `DEC-HW-04`, `DEC-HW-06`, `DEC-HW-07` |
| **4** | Pump control state machine | Firmware (`lib/PumpController/`) | Phase 2–3 interfaces |
| **5** | Safety and fault management | Firmware (`lib/SafetyManager/`) | Hardware safety spec review |
| **6** | Persistent storage | Firmware (`lib/StorageManager/`) | `DEC-HW-01`, `DEC-HW-02` (Partitions + LittleFS), `DEC-HW-05` |
| **7** | Predictive intelligence engine | Firmware (`lib/PredictionEngine/`) | `DEC-SEC-04` (Fallback defaults) |
| **8** | Wi-Fi connectivity and provisioning | Firmware (`lib/ConnectivityManager/`) | Phase 6 NVS storage |
| **9** | Embedded web server and REST API | Firmware (`lib/WebServer/`, `lib/Telemetry/`) | `RISK-04` (`CONFIG_HTTPD_WS_SUPPORT` check), `DEC-SEC-01` |
| **10** | Authentication and authorization | Firmware (`lib/Authentication/`) | `DEC-SEC-02`, `DEC-SEC-03`, `DEC-HW-08` |
| **11** | Dashboard foundation and simulated telemetry | Dashboard (`dashboard/`) | API schema contract from Phase 9 |
| **12** | Animated water tank and live metrics | Dashboard (`dashboard/`) | Phase 11 foundation |
| **13** | Analytics, settings and sensor configuration | Dashboard (`dashboard/`) | Phase 12 components |
| **14** | Dashboard and firmware integration | Build Script + Firmware + Dashboard | `DEC-HW-02` (`webui` partition + `buildfs`) |
| **15** | BLE integration | Firmware (`lib/ConnectivityManager/`) | Flash/RAM budget check (NimBLE) |
| **16** | Predictive maintenance and diagnostics | Firmware (`lib/Diagnostics/`) + Dashboard | Phase 7 & 14 |
| **17** | Security hardening and OTA updates | Firmware + Security Docs | `DEC-SEC-01`, OTA partition size |
| **18** | Hardware validation | Bench & Field Testing | Explicit user approval for flashing hardware |
| **19** | Firebase and cloud integration | Firmware + Cloud Bridge | Explicit cloud config & TLS RAM budget |
| **20** | Production readiness | QA, Compliance, Release Packaging | All phases & hardware sign-off |

---

## Detailed Phase Plan

### Phase 1 — Existing Project Inspection and Architecture
- **Objective**: Inspect existing PlatformIO setup, establish baseline build, define engineering rules, architecture, requirements, roadmap, and decision register.
- **Deliverables**: `AGENTS.md`, `docs/requirements.md`, `docs/architecture.md`, `docs/development-roadmap.md`, `docs/progress.md`.
- **Exit Criteria**: Baseline `pio run` succeeds cleanly; zero unauthorized modifications to `platformio.ini` or existing source files; user approves Phase 1 and resolves Phase 2 gates.

### Phase 2 — Hardware Abstraction Layer (HAL)
- **Objective**: Establish centralized configuration headers and hardware abstraction interfaces so domain modules never touch raw ESP32 pins or Arduino globals directly.
- **Prerequisites**: User approval of `DEC-DEV-01` (`[env:native]` test env in `platformio.ini`) and initial pinout/placeholder review (`DEC-HW-03`, `DEC-HW-04`, `DEC-HW-05`, `DEC-HW-08`).
- **Deliverables**:
  - `include/board_config.h`, `include/app_config.h`, `include/version.h`
  - `docs/hardware-specification.md`
  - `lib/Board/`: HAL interfaces (`IGpio`, `IAdc`, `IRelay`, `IClock`, `IWatchdog`, `IPulseCounter`, `II2cBus`, `IRs485Bus`), ESP32 concrete implementations, mock HAL for `native` tests, fail-safe boot-OFF relay initialization, optional I2C external ADC/RTC/FRAM/GPIO-expander scaffolding.
  - `test/test_board_hal/`: Unity tests verifying fail-safe default OFF and HAL contract behavior.
- **Exit Criteria**: `pio run` and `pio test -e native` pass; pump relay defaults strictly to OFF on initialization.

### Phase 3 — Universal Sensor Management
- **Objective**: Build the extensible sensor driver framework, signal conditioning, tank geometry volume conversion, calibration, and real-time sensor health/fault detection.
- **Prerequisites**: `DEC-HW-04`, `DEC-HW-06`, `DEC-HW-07`.
- **Deliverables**:
  - `docs/sensor-interfaces.md`
  - `lib/Sensors/`: `ILevelSensor` and `IAuxSensor` base contracts + drivers (ultrasonic, float, discrete reed, resistive reed ladder, hydrostatic/analog pressure, conductive pulsed probe, capacitive, 4–20 mA, 0–10 V, RS485/Modbus RTU, flow meter PCNT, AC voltage/current, temperature, leakage, source level, overflow, contactor feedback).
  - `lib/SensorManager/`: sampling scheduler, median/EWMA filtering, calibration curves, tank volume calculators (cylindrical/rectangular/lookup), health validator (open/short loop, stuck-value, implausible `dL/dt`, timeout).
  - `test/test_sensor_manager/`: Unity tests for calibration, filtering, volume math, and every fault detection condition.
- **Exit Criteria**: All sensor math and fault detection Unity tests pass on `native`; firmware builds cleanly on `esp32dev`.

### Phase 4 — Pump Control State Machine
- **Objective**: Implement the deterministic pump control FSM, command queue arbitration, Auto/Manual/Fallback mode switching, anti-short-cycling, and contactor feedback verification.
- **Deliverables**:
  - `lib/PumpController/`: deterministic FSM (`BOOT_SAFE_OFF`, `IDLE`, `PRE_START_CHECK`, `PUMPING_AUTO`, `PUMPING_MANUAL`, `PUMPING_FALLBACK`, `COOLDOWN`, `FAULT_LOCKOUT`, `EMERGENCY_STOP`), command queue integration, hysteresis, min-run/cooldown timers, contactor mismatch detection.
  - `test/test_pump_controller/`: comprehensive Unity state-transition and edge-case test suite.
- **Exit Criteria**: Every legal and illegal state transition verified in Unity; boot-to-OFF and contactor mismatch behaviors proven deterministic.

### Phase 5 — Safety and Fault Management
- **Objective**: Implement independent software safety supervision, fault latching/acknowledgement, electrical/dry-run/overflow/max-runtime interlocks, and Core 1 FreeRTOS + TWDT isolation.
- **Deliverables**:
  - `docs/safety-specification.md`
  - `lib/SafetyManager/`: veto hierarchy, independent overflow handler (ISR-notified), multi-signal dry-run detector (source sensor + flow + AC current), electrical guard (under/over-voltage, over-current, motor temp), leakage guard, hard max-runtime timer, fault registry & acknowledgement rules.
  - Core 1 FreeRTOS task wiring (`SafetyTask`, `SensorTask`, `ControlTask`) with hardware TWDT subscription in `src/main.cpp`.
  - `test/test_safety_manager/`: Unity fault-injection tests proving manual/remote commands can never bypass critical interlocks.
- **Exit Criteria**: 100% of safety-veto and fault-latching Unity tests pass without weakening any interlock; Core 1 task structure compiles cleanly.

### Phase 6 — Persistent Storage
- **Objective**: Implement resilient, power-loss-safe storage across NVS (`Preferences`), dedicated `datafs` LittleFS partition, and optional external FRAM—strictly isolated from `uploadfs` web asset flashes.
- **Prerequisites**: User approval of `DEC-HW-01`, `DEC-HW-02` (custom partition table + `board_build.filesystem = littlefs`), and `DEC-HW-05`.
- **Deliverables**:
  - Approved custom partition table (`partitions/tankview_*.csv`) and `platformio.ini` update.
  - `lib/StorageManager/`: schema-versioned CRC32-validated NVS store, `datafs` bounded circular history/fault/audit log store, FRAM abstraction for high-frequency counters, factory reset preserving/regenerating safe defaults, Core 0 `StorageTask` batching.
  - `test/test_storage_manager/`: serialization, CRC corruption recovery, schema migration, and ring-buffer wraparound Unity tests.
- **Exit Criteria**: Storage tests pass; `pio run` and `pio run -t buildfs` succeed; verified separation between `webui` and `datafs` partitions.

### Phase 7 — Predictive Intelligence Engine
- **Objective**: Build the explainable statistical learning engine for fill-rate learning, hourly/daily consumption profiling, virtual level estimation, uncertainty tracking, pump degradation alerts, and restricted fallback mode.
- **Prerequisites**: `DEC-SEC-04`.
- **Deliverables**:
  - `docs/prediction-engine.md`
  - `lib/PredictionEngine/`: EWMA fill-rate & Welford variance estimator, 24h × weekday/weekend consumption table, flow-balance virtual level integrator, growing uncertainty model, outlier rejection, anomaly/leak/degradation detector, restricted fallback advisor with strict runtime caps, persistence hooks to `StorageManager`.
  - `simulator/`: deterministic tank & usage physics simulator for validating learning convergence and sensor-failure fallback scenarios.
  - `test/test_prediction_engine/`: Unity tests verifying learning convergence, `MEASURED` vs. `ESTIMATED` tagging, uncertainty growth, and inability to override safety interlocks.
- **Exit Criteria**: Predictive engine converges accurately on simulated 14-day datasets; all safety/fallback invariants pass Unity tests.

### Phase 8 — Wi-Fi Connectivity and Provisioning
- **Objective**: Implement offline-resilient Wi-Fi Station (STA) and SoftAP provisioning/fallback manager with mDNS discovery and clean hooks for future BLE/cloud transports.
- **Deliverables**:
  - `lib/ConnectivityManager/`: STA/AP state machine, exponential reconnect backoff, automatic AP fallback on STA loss, network scan API, static IP / DHCP config, mDNS (`tankview-<id>.local`), optional local SNTP sync when internet happens to exist (never required), Core 0 `NetworkTask`.
  - `test/test_connectivity_manager/`: Unity tests for STA/AP fallback state transitions and reconnect backoff.
- **Exit Criteria**: Compiles cleanly; Core 1 control tasks remain completely unaffected by Wi-Fi disconnects/reconnects.

### Phase 9 — Embedded Web Server and REST API
- **Objective**: Implement the embedded HTTP/HTTPS server, REST API endpoints, authenticated WebSocket telemetry hub, and gzipped LittleFS static asset serving.
- **Prerequisites**: Verify `CONFIG_HTTPD_WS_SUPPORT` in Arduino-ESP32 `2.0.17` SDK (`RISK-04`); approve `ArduinoJson` dependency and `DEC-SEC-01`.
- **Deliverables**:
  - `docs/api-specification.md` (complete OpenAPI-style REST & WebSocket contract shared with dashboard)
  - `lib/Telemetry/`: thread-safe `SystemStateSnapshot` JSON serializer, bounded telemetry ring buffer, 1 Hz + event-driven WebSocket broadcaster.
  - `lib/WebServer/`: `esp_https_server` (with dev HTTP toggle if needed), route handlers for telemetry, pump control, sensor config/calibration, tank/device settings, Wi-Fi config, history/audit queries, static `.gz` asset delivery from `webui` LittleFS with `Cache-Control` and security headers.
  - `test/test_telemetry_api/`: Unity tests for JSON serialization, input validation, and bounded payload sizes.
- **Exit Criteria**: Firmware compiles cleanly within RAM/Flash budgets; API contract documented and schema-tested.

### Phase 10 — Authentication and Authorization
- **Objective**: Implement full server-side security: unique initial credentials, forced initial password change, salted PBKDF2-HMAC-SHA256, CSPRNG sessions, RBAC, CSRF, rate limiting, physical password recovery, and audit logging.
- **Prerequisites**: `DEC-SEC-01`, `DEC-SEC-02`, `DEC-SEC-03`, `DEC-HW-08`.
- **Deliverables**:
  - `docs/security.md` (threat model, PBKDF2 parameters, session/CSRF design, Local CA / HTTPS browser trust guide, recovery procedure)
  - `lib/Authentication/`: user store (NVS), PBKDF2-HMAC-SHA256 (`mbedtls`), constant-time compare, CSPRNG session table (`esp_fill_random`), expiry & logout invalidation, RBAC middleware (`admin`/`operator`/`viewer`), CSRF token validation, per-IP/account rate limiter, physical 10 s recovery button workflow, persistent audit log writer.
  - Protected REST + WebSocket upgrade enforcement wired into `lib/WebServer/`.
  - `test/test_authentication/`: Unity tests for PBKDF2 verification, RBAC matrix, CSRF rejection, session expiry/invalidation, rate limiting, and forced password change.
- **Exit Criteria**: Zero plaintext passwords anywhere; every protected endpoint and WebSocket rejects unauthenticated (`401`) and unauthorized (`403`) access in tests.

### Phase 11 — Dashboard Foundation and Simulated Telemetry
- **Objective**: Scaffold the Preact + strict TypeScript + Vite + Tailwind CSS dashboard with zero external network dependencies, light/dark themes, authentication UI, routing, and realistic mock telemetry/API transport.
- **Deliverables**:
  - `dashboard/` project setup (`package.json`, `tsconfig.json` strict, `vite.config.ts`, Tailwind config, Vitest + Playwright config).
  - Responsive layout shell (mobile-first navigation, theme switcher, offline-safe typography, blue water-inspired design tokens).
  - `dashboard/src/mocks/`: physics-based mock tank, pump, sensor, fault, and RBAC auth server for local browser development.
  - Login screen, forced first-login password change flow, and role-aware route guards.
  - Unit tests (Vitest) for auth store, theme manager, and mock transport.
- **Exit Criteria**: `npm run build` succeeds with zero external CDN URLs; Vitest suite passes; login & responsive shell verified.

### Phase 12 — Animated Water Tank and Live Metrics
- **Objective**: Build the flagship real-time dashboard view with browser-executed animated SVG water tank, live sensor/electrical metrics, pump controls, and fault banners.
- **Deliverables**:
  - Animated SVG water tank component (dual layered CSS/SVG moving water waves, smooth fill transitions, threshold markers, overflow indicator, `MEASURED` vs. `ESTIMATED` visual treatment + confidence/uncertainty badge).
  - Live metric cards: water level %, volume/capacity, pump status, pumping duration, predicted time until full, inlet/outlet flow rate, AC voltage & current, water/pump temperature, sensor health matrix.
  - Role-gated pump controls (Auto/Manual toggle, Start/Stop, E-Stop confirmation, Fallback indicator) and active fault banner with acknowledgement modal.
  - Vitest component tests + Playwright responsive & animation checks.
- **Exit Criteria**: Smooth 60 fps browser-side SVG animation; clear distinction between measured and estimated levels; all tests pass.

### Phase 13 — Analytics, Settings and Sensor Configuration
- **Objective**: Complete all remaining dashboard pages for historical analytics, sensor setup/calibration, device settings, Wi-Fi management, user management, and password settings.
- **Deliverables**:
  - Historical Analytics page (tree-shaken Chart.js: water level history, hourly/daily consumption patterns, pump runtime & efficiency trends).
  - Sensor Configuration & Calibration wizard (sensor type selection, tank geometry, empty/full calibration, auxiliary sensor thresholds).
  - Device Settings page (hysteresis, safety limits, fallback mode policy, RTC/time, backup/restore, audit log viewer).
  - Wi-Fi Configuration page (network scan, STA credentials, AP settings, static IP).
  - Admin User Management page (create/edit/disable users, role assignment, password reset) & self-service Change Password page.
  - Full Vitest + Playwright E2E coverage across `admin`, `operator`, and `viewer` roles.
- **Exit Criteria**: All 21 required dashboard capabilities implemented and passing Vitest + Playwright against mock services; production bundle remains within gzipped size target (<= 300 KB).

### Phase 14 — Dashboard and Firmware Integration
- **Objective**: Connect the Preact dashboard to live ESP32 REST & WebSocket APIs, automate production asset compression/copying into `data/`, validate partition fit, and verify `pio run -t buildfs`.
- **Deliverables**:
  - `dashboard/src/services/esp32Transport.ts` (live REST + authenticated WebSocket with reconnect & CSRF handling).
  - `scripts/build_dashboard.mjs` (build -> gzip -> copy to `data/` preserving non-web files -> validate size against `webui` partition budget -> clear error reporting).
  - `docs/testing-strategy.md`
  - End-to-end verification of `pio run` and `pio run -t buildfs`.
- **Exit Criteria**: Dashboard builds, compresses within budget, packs cleanly into LittleFS image, and passes contract tests against firmware API schemas.

### Phase 15 — BLE Integration
- **Objective**: Add local Bluetooth Low Energy (NimBLE) provisioning, status telemetry, and authenticated local control routed through `PumpController` & `SafetyManager`.
- **Prerequisites**: Verify Flash/RAM headroom with `h2zero/NimBLE-Arduino`.
- **Deliverables**:
  - BLE GATT service inside `lib/ConnectivityManager/` (read telemetry/status, authenticated Wi-Fi provisioning, authenticated pump control commands routed strictly through `PumpCommandQueue`).
  - BLE security pairing/session authentication and Wi-Fi/BLE coexistence tuning.
- **Exit Criteria**: Firmware fits cleanly in OTA partition with >= 60 KB free heap; BLE commands enforce safety and auth rules.

### Phase 16 — Predictive Maintenance and Diagnostics
- **Objective**: Implement long-term pump health scoring, runtime/cycle wear tracking, fill-efficiency degradation trends, system diagnostics (heap, stack, reset reasons, coredump status), and dashboard diagnostics views.
- **Deliverables**:
  - `lib/Diagnostics/`: pump efficiency baseline vs. rolling trend, current-per-liter anomaly scoring, cycle/runtime counters, MCU health telemetry, self-test endpoint.
  - Dashboard Diagnostics & Predictive Maintenance panel.
  - Unity + Vitest tests for degradation detection thresholds.
- **Exit Criteria**: Simulated pump wear and leak scenarios accurately trigger maintenance alerts without false positives during normal usage.

### Phase 17 — Security Hardening and OTA Updates
- **Objective**: Harden TLS/HTTPS production config, add signed/authenticated firmware & `webui` OTA update flow with rollback verification, complete security review, and document optional production flash-encryption/secure-boot guidance (without executing irreversible eFuse writes).
- **Deliverables**:
  - Authenticated Admin-only OTA update endpoints (firmware `app0`/`app1` + `webui` LittleFS) with SHA-256 verification and automatic rollback if self-test fails (`esp_ota_mark_app_valid_cancel_rollback`).
  - Hardened HTTP security headers (`CSP`, `X-Content-Type-Options`, `X-Frame-Options`, `Strict-Transport-Security`), brute-force tests, and security audit checklist in `docs/security.md`.
- **Exit Criteria**: Security regression tests pass; OTA rollback logic verified; zero irreversible hardware eFuse operations performed.

### Phase 18 — Hardware Validation
- **Objective**: Perform structured bench and hardware-in-the-loop verification on physical TankView 2.0 electronics and sensors (requires explicit user approval before flashing).
- **Deliverables**:
  - Hardware validation test report (relay boot-OFF oscilloscope capture, overflow shutoff latency < 100 ms, dry-run trip tests, sensor calibration accuracy across supported sensors, AC voltage/current calibration, brownout/power-loss soak test, 72-hour continuous stability + heap-leak check).
- **Exit Criteria**: All safety interlocks and electrical isolation requirements physically verified on bench hardware and signed off.

### Phase 19 — Firebase and Cloud Integration
- **Objective**: Add optional, non-blocking outbound Firebase integration for remote telemetry sync, cloud alerting, and audited remote commands—while preserving 100% offline autonomy when internet is absent.
- **Deliverables**:
  - Optional cloud connector module inside `lib/ConnectivityManager/` (outbound TLS only, offline queue buffering, conflict-safe config sync, remote pump commands routed through `PumpController` + `SafetyManager`).
  - Feature flag allowing complete disablement for air-gapped deployments.
- **Exit Criteria**: Device operates seamlessly with internet disconnected/reconnected; TLS memory stays within budget; remote commands cannot bypass local safety interlocks.

### Phase 20 — Production Readiness
- **Objective**: Finalize manufacturing provisioning scripts, BOM/documentation, release packaging, field commissioning guide, and `v2.0.0` release sign-off.
- **Deliverables**:
  - Complete `README.md`, `CHANGELOG.md`, `hardware/` BOM/pinouts, factory provisioning script (unique initial admin credentials + device certificate), final QA report, and release tag `v2.0.0`.
- **Exit Criteria**: All firmware unit tests, dashboard Vitest/Playwright tests, `pio run`, `pio run -t buildfs`, security audit, and hardware validation checks signed off for Sightek Nigeria Limited production release.
