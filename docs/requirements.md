# TankView 2.0 — System Requirements Specification

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 1 Baseline (Draft for Review)  
**Target Platform**: ESP32 (`esp32dev`, Arduino-ESP32 `2.0.17` / ESP-IDF `4.4.7`, PlatformIO)

---

## 1. Product Overview & Operational Context

TankView 2.0 is an intelligent, predictive, self-learning, and fault-tolerant embedded water management controller designed for residential, commercial, and light-industrial water storage installations in Nigeria and comparable environments.

### Environmental & Operational Realities
- **Offline-First Operation**: Must deliver full automatic control, safety protection, predictive intelligence, local web UI, authentication, and historical analytics with **zero internet connectivity**.
- **Power Instability**: Frequent utility grid outages, generator/inverter switchovers, under-voltage brownouts, and over-voltage surges require fail-safe boot behavior, persistent state recovery, and electrical supply monitoring.
- **Intermittent Water Sources**: Boreholes, municipal mains, and underground reservoirs frequently run dry; dry-run protection must combine direct source sensing, flow verification, and electrical pump signatures.
- **Sensor Diversity & Field Reliability**: Installations vary from basic float switches to industrial 4–20 mA hydrostatic transmitters or RS485 Modbus probes. Primary level sensors are prone to fouling, condensation, cable damage, or drift—requiring fault detection and restricted predictive fallback.

---

## 2. Existing Platform Constraints

| Constraint | Requirement |
|---|---|
| Primary Toolchain | PlatformIO (`pio run`, `pio test`, `pio run -t buildfs`, `pio run -t upload`, `pio run -t uploadfs`, `pio device monitor`) |
| Root Directory | Existing PlatformIO project root (`tankview device v2/`) — no nested firmware projects |
| MCU & Framework | Existing ESP32 (`esp32dev`, 240 MHz dual-core) + Arduino-ESP32 `2.0.17` (retained unless migration explicitly approved) |
| Resource Envelope | `320 KB` usable DRAM (no PSRAM currently configured), `4 MB` Flash (default `app0`/`app1` = 1,280 KiB each, `spiffs` = 1,408 KiB) |
| Zero External Web Assets | All dashboard HTML, JS, CSS, SVG, icons, and fonts must be bundled locally on ESP32 LittleFS |

---

## 3. Functional Requirements

### 3.1 Universal Water-Level & Peripheral Sensing (`FR-SEN`)
- **FR-SEN-01**: Provide a hardware-abstracted universal sensor layer supporting runtime configuration and calibration of water-level sensors:
  - Ultrasonic (e.g., JSN-SR04T / A02YYUW UART or trigger/echo)
  - Mechanical float switches (NO/NC, single or multi-point)
  - Discrete reed switch level columns
  - Resistive reed switch ladder sensors
  - Hydrostatic submersible pressure transmitters
  - Analog voltage/ratiometric pressure sensors
  - Conductive water-level probes (AC/pulsed excitation to prevent electrolysis)
  - Capacitive water-level sensors
  - Industrial 4–20 mA current loop sensors
  - Industrial 0–10 V analog sensors
  - RS485 / Modbus RTU sensors
- **FR-SEN-02**: Support auxiliary sensing and peripheral expansion:
  - Inlet and outlet flow meters (pulse/Hall-effect via hardware pulse counter or interrupt)
  - AC current monitoring (CT / RMS sensor for pump load & dry-run detection)
  - AC voltage monitoring (mains/generator under-voltage and over-voltage protection)
  - Water and pump/motor temperature sensors (e.g., DS18B20 / NTC / PT1000)
  - Water leakage sensors
  - Source-water (borehole/sump) level sensors
  - Independent high-level overflow switch input
  - Contactor / pump auxiliary feedback input (verifies pump actually energized/de-energized)
  - External ADC (I2C/SPI, e.g., ADS1115) for high-resolution Wi-Fi-safe analog acquisition
  - External RTC (I2C, e.g., DS3231) for accurate offline timekeeping across power cycles
  - External FRAM (I2C/SPI, e.g., MB85RC256V) for high-endurance operational state persistence
  - GPIO expander (I2C/SPI, e.g., MCP23017 / PCF8574) for scalable I/O
  - Relay outputs, audible buzzer, status LEDs, physical pushbuttons
  - Optional local display (OLED/LCD) and LoRa expansion interface
- **FR-SEN-03**: Apply configurable signal conditioning in software: median/outlier rejection, moving average/EWMA smoothing, deadband/hysteresis, calibration curves (min/max empty/full offsets, tank geometry volume mapping for cylindrical/rectangular/custom tanks).
- **FR-SEN-04**: Continuously evaluate sensor health: open-circuit/short-circuit detection (e.g., < 3.6 mA or > 21 mA on 4–20 mA), out-of-range readings, stuck-value detection during active pumping, implausible rate-of-change (`dL/dt`), and communication timeout.

### 3.2 Pump Control (`FR-PMP`)
- **FR-PMP-01**: Implement a deterministic Finite State Machine (FSM) governing all pump operations (`BOOT_SAFE_OFF`, `IDLE`, `PRE_START_CHECK`, `PUMPING_AUTO`, `PUMPING_MANUAL`, `PUMPING_FALLBACK`, `COOLDOWN`, `FAULT_LOCKOUT`, `EMERGENCY_STOP`).
- **FR-PMP-02**: Support configurable automatic hysteresis thresholds (low-level start %, high-level stop %), minimum rest/cooldown intervals (anti-short-cycling), minimum run time (subject to safety cutoffs), and scheduled quiet hours/windows.
- **FR-PMP-03**: Support authenticated manual start/stop (web UI, physical button, future BLE/cloud) with optional manual run-duration limit, while still enforcing all critical safety interlocks.
- **FR-PMP-04**: Support contactor auxiliary feedback verification: detect welded contactor (pump energized when commanded OFF) and failed contactor/coil (pump not energized when commanded ON).

### 3.3 Safety & Fault Tolerance (`FR-SAF`)
- **FR-SAF-01**: Pump output MUST default to OFF on power-on, software reset, brownout reset, panic/exception, and hardware watchdog timeout.
- **FR-SAF-02**: Independent overflow protection: immediately stop pump and latch overflow alert when independent high-level overflow sensor triggers, regardless of primary level sensor reading or operating mode.
- **FR-SAF-03**: Dry-run protection: halt pump if source-water sensor indicates low source, OR if inlet flow remains below minimum threshold after priming grace period, OR if AC current signature indicates dry-running/unloaded pump.
- **FR-SAF-04**: Electrical protection: inhibit start or trip pump on AC under-voltage, over-voltage, over-current/locked-rotor, or motor over-temperature.
- **FR-SAF-05**: Maximum continuous runtime guard: hard upper bound on single pump session duration, independent of sensor readings and predictions.
- **FR-SAF-06**: Water leakage protection: raise fault and optionally inhibit/stop pumping when leakage sensor triggers.
- **FR-SAF-07**: Classify faults by severity (`INFO`, `WARNING`, `RECOVERABLE_FAULT`, `CRITICAL_LOCKOUT`). Critical lockouts (e.g., welded contactor, repeated dry-run, hardware overflow fault, severe electrical fault) require explicit operator/admin acknowledgement after safe condition restoration.
- **FR-SAF-08**: Subscribe time-critical control and safety tasks to the ESP32 Task Watchdog Timer (TWDT) so firmware stalls automatically reset the MCU into `BOOT_SAFE_OFF`.

### 3.4 Predictive Intelligence & Self-Learning (`FR-PRD`)
- **FR-PRD-01**: Use explainable, lightweight statistical models (EWMA, Welford rolling mean/variance, time-of-day consumption buckets) suitable for ESP32 without requiring neural networks.
- **FR-PRD-02**: Learn normal tank-filling rate (`L/min` and `%/min`) during validated normal pump cycles and maintain variance/uncertainty bounds.
- **FR-PRD-03**: Learn hourly (24-bucket) and weekday/weekend water consumption profiles from level-drop and outlet-flow observations.
- **FR-PRD-04**: Predict remaining pumping duration ("time until full") and estimated time until next refill ("autonomy remaining") with explicit confidence/uncertainty intervals.
- **FR-PRD-05**: Maintain a virtual water-level estimator by integrating inlet and outlet flow measurements (and learned baseline consumption when outlet flow is unavailable) from the last trusted measurement, with monotonically growing uncertainty bounds over time.
- **FR-PRD-06**: Detect abnormal pumping behavior (significantly slower fill rate, zero fill progression, elevated current per liter pumped, unexpected rapid level drop / possible pipe leak) and surface predictive maintenance alerts for pump degradation.
- **FR-PRD-07**: Persist learned statistical parameters and counters across power cycles and reboots.
- **FR-PRD-08**: Provide a **Restricted Predictive Fallback Mode** when the primary water-level sensor fails:
  - Must be explicitly opt-in/configurable by an Administrator.
  - Clearly marks water level as `ESTIMATED` (never `MEASURED`) along with confidence percentage / uncertainty band.
  - Strictly caps maximum pump runtime to a conservative fraction of learned fill duration (bounded by hard safety max runtime) and requires at least one healthy corroborating signal (inlet flow, current monitor, or independent overflow switch) to remain operational.
  - Never overrides independent overflow, dry-run, electrical, or watchdog interlocks.

### 3.5 Local Connectivity & Future Expansion (`FR-CON`)
- **FR-CON-01**: Operate in Wi-Fi Station (STA) mode on local LAN with automatic reconnect backoff and mDNS discovery (`tankview.local` / device-unique hostname).
- **FR-CON-02**: Provide Wi-Fi SoftAP mode for initial commissioning, local direct access when no router exists, and automatic AP fallback if STA fails to connect within a configurable timeout.
- **FR-CON-03**: Design connectivity interfaces cleanly to accommodate future **BLE** provisioning/local control (Phase 15) and **Firebase/Cloud** telemetry & remote monitoring (Phase 19) without coupling them to core safety/control modules.

### 3.6 Embedded Web Dashboard (`FR-WEB`)
- **FR-WEB-01**: Build a mobile-first, responsive single-page application using **Preact, TypeScript (strict), Vite, Tailwind CSS, Chart.js, and Lucide icons**, served directly from ESP32 LittleFS.
- **FR-WEB-02**: Include all required views and widgets:
  - Animated SVG water tank with smooth moving water waves (browser-side CSS/SVG animation)
  - Water-level percentage, current volume (L), and total tank capacity (L)
  - Clear visual badge distinguishing `MEASURED` vs. `ESTIMATED` level and displaying prediction confidence / uncertainty
  - Pump status, current pumping duration, and predicted time until full
  - Sensor health matrix (primary, source, overflow, flow, electrical, temperature, leak)
  - Live water flow rate (inlet/outlet), AC voltage & current, and water/pump temperature
  - Active faults banner & fault history/acknowledgement workflow
  - Historical analytics charts (level, consumption, pump runtime, fill efficiency)
  - Pump controls (Auto/Manual mode switch, Start/Stop, Emergency Stop, Fallback status)
  - Sensor configuration, tank geometry, and calibration wizard
  - Device settings (thresholds, safety limits, RTC/time, backup/restore, OTA in Phase 17)
  - User management (Admin only: create/disable users, reset passwords, assign roles)
  - Wi-Fi configuration (scan, STA credentials, AP settings, static IP)
  - Login, forced initial password change, and self-service password management
- **FR-WEB-03**: Visual design: blue water-inspired accent palette, clean typography using system/locally bundled fonts, responsive mobile/tablet/desktop grid, and light/dark theme toggle.
- **FR-WEB-04**: Develop initially against simulated telemetry and mock REST/WebSocket services (Phases 11–13) before integrating live firmware endpoints (Phase 14).

### 3.7 Authentication, Authorization & Security (`FR-SEC`)
- **FR-SEC-01**: Provision unique initial administrator credentials per device (derived/printed at manufacturing or displayed once on physical commissioning interface — never a hardcoded universal default password in source code).
- **FR-SEC-02**: Enforce mandatory password change on first administrator login before allowing operational configuration or control.
- **FR-SEC-03**: Hash all passwords server-side on ESP32 using salted **PBKDF2-HMAC-SHA256** (minimum 16-byte random salt, configurable iteration count tuned for ESP32 responsiveness vs. brute-force resistance, e.g., 10,000–20,000 iterations on Core 0).
- **FR-SEC-04**: Issue cryptographically random session tokens (`esp_fill_random`, >= 256 bits) with sliding/absolute expiration, explicit logout invalidation, and bounded concurrent session table.
- **FR-SEC-05**: Enforce login rate limiting / temporary lockout per client IP / account after repeated failed attempts.
- **FR-SEC-06**: Implement Role-Based Access Control (RBAC):
  - `admin`: full configuration, user management, calibration, safety settings, OTA, pump control, viewing.
  - `operator`: pump control (Auto/Manual/Stop), fault acknowledgement (non-admin), viewing telemetry and analytics.
  - `viewer`: read-only access to dashboard telemetry, charts, and status.
- **FR-SEC-07**: Authenticate every protected REST API endpoint and every WebSocket upgrade/session; reject unauthenticated requests with `401` and unauthorized role actions with `403`.
- **FR-SEC-08**: Enforce CSRF protection on all state-changing REST requests (`POST`, `PUT`, `PATCH`, `DELETE`) via custom header / double-submit CSRF token tied to the session.
- **FR-SEC-09**: Support physical password recovery via dedicated hardware button sequence (e.g., hold recovery button for 10 seconds during boot or runtime with visual/audible confirmation) that resets admin credentials to a freshly generated recovery state and logs an audit event.
- **FR-SEC-10**: Record security and operational events in a persistent bounded **audit log** (logins, failed logins, password changes, role edits, manual pump actions, safety overrides/acknowledgements, config changes, physical recovery).
- **FR-SEC-11**: Support **HTTPS (TLS)** for production local network operation and document browser certificate trust procedures (local CA / device certificate / fingerprint verification).

### 3.8 Persistent Storage & Data Integrity (`FR-STR`)
- **FR-STR-01**: Persist device configuration, calibration parameters, authentication records, learned statistical model state, time-series history, fault logs, and audit logs across power loss.
- **FR-STR-02**: Protect stored records with schema versioning and integrity validation (CRC32/checksum or atomic write-and-rename) to tolerate mid-write power outages.
- **FR-STR-03**: Isolate operational data from web dashboard static assets so `pio run -t uploadfs` NEVER destroys configuration, credentials, learned models, or operational history.

---

## 4. Non-Functional Requirements (`NFR`)

| ID | Category | Target |
|---|---|---|
| NFR-01 | Safety Response Time | Independent overflow / E-stop relay shutoff latency < `100 ms` (target < `20 ms` via ISR + `SafetyTask`) |
| NFR-02 | Control Loop Determinism | `PumpController` & `SafetyManager` run on Core 1 with zero dependency on Wi-Fi/HTTP availability |
| NFR-03 | Telemetry Latency | WebSocket telemetry updates every `1 s` (or immediately on pump/fault state change) |
| NFR-04 | Memory Headroom | Maintain >= `60 KB` free contiguous heap during steady-state Wi-Fi + active web session |
| NFR-05 | Dashboard Asset Size | Total gzipped dashboard bundle <= `300 KB` (well within `webui` LittleFS partition budget) |
| NFR-06 | Flash Endurance | Avoid high-frequency flash writes; batch NVS/LittleFS flushes or offload rapid counters to FRAM |
| NFR-07 | Offline Availability | 100% core functionality available indefinitely with no WAN/internet access |
| NFR-08 | Testability | >= 80% unit test coverage on pure domain logic (`PumpController`, `SafetyManager`, `PredictionEngine`, `Authentication`) via host `native` Unity tests + Vitest/Playwright for dashboard |

---

## 5. Hardware Safety Requirements Beyond Software

Software alone **cannot** guarantee physical safety in the event of MCU lockup, welded relay contacts, EMI corruption, or power-stage failure. Production TankView 2.0 hardware MUST incorporate:

1. **Fail-Safe Relay & Contactor Topology**: Use Normally-Open (NO) contacts on the pump control relay and external AC power contactor so loss of MCU power or coil drive always de-energizes the pump.
2. **Hardwired Emergency Overflow Interlock**: Wire a dedicated mechanical high-level float switch (Normally-Closed, opens on overflow) **in electrical series** with the pump contactor coil so physical overflow cuts power even if the ESP32 freezes.
3. **Hardwired Dry-Run / Pressure Cutout (Recommended)**: Where feasible, provide a series low-level source cutout or external motor protection relay.
4. **Electrical Protection & Isolation**:
   - Upstream MCB + RCD/RCCB and Surge Protection Device (SPD) on AC mains input.
   - Motor Thermal Overload Relay matched to pump FLA (Full Load Amps).
   - Galvanic isolation (optocouplers / isolated relay driver / isolated AC voltage & current sensing transformers) between 230 V AC mains and 3.3 V MCU domain.
   - Transient voltage suppression (flyback diodes on DC relay coils, RC snubbers/MOVs across AC contactor coils, TVS diodes on external sensor lines and RS485 bus).
5. **Brownout & Power-Rail Integrity**: Clean 5 V / 3.3 V power supply with hold-up capacitance and ESP32 brownout detector enabled, plus pull-down resistors on pump relay GPIO lines so outputs stay strictly LOW during ESP32 reset/bootloader strapping.
6. **Contactor Auxiliary Feedback**: Provide an isolated auxiliary contact (or optically isolated AC-present sense on the load side of the contactor) back to the ESP32 to detect welded contacts or tripped overload relays.
