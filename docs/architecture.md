# TankView 2.0 — System Architecture & Technical Design

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 1 Baseline Architecture  
**Applies To**: Existing PlatformIO Project (`tankview device v2`)

---

## 1. Existing Project Assessment (Phase 1 Inspection)

An inspection of the existing workspace established the following verified baseline:

| Inspection Area | Verified Finding |
|---|---|
| `platformio.ini` | Single env `[env:esp32dev]`, `platform = espressif32`, `board = esp32dev`, `framework = arduino`. No `lib_deps`, `build_flags`, `monitor_speed`, `board_build.filesystem`, or custom partition table configured. |
| Platform & Packages | `espressif32 @ 6.8.1`, `framework-arduinoespressif32 @ 3.20017.0` (Arduino-ESP32 `2.0.17` on **ESP-IDF `v4.4.7-dirty`**), `toolchain-xtensa-esp32 @ 8.4.0+2021r2-patch5`, `tool-esptoolpy @ 4.5.1`. |
| MCU & Memory | ESP32 (dual-core Xtensa LX6 @ 240 MHz), `320 KB` usable DRAM (`327,680 B`), `4 MB` Flash (`DIO/QSPI`), **PSRAM not configured/enabled**. |
| Partition Scheme | `ARDUINO_PARTITION_default` (decoded from `.pio/build/esp32dev/partitions.bin`): `nvs` (20 KiB), `otadata` (8 KiB), `app0` (1,280 KiB), `app1` (1,280 KiB), `spiffs` (1,408 KiB), `coredump` (64 KiB). |
| LittleFS Status | `LittleFS` & `esp_littlefs` are bundled in Arduino-ESP32 `2.0.17`, **but not enabled** in `platformio.ini` (PlatformIO defaults to SPIFFS for `buildfs`/`uploadfs`). |
| Existing Source Code | Default PlatformIO boilerplate only (`src/main.cpp`, 18 lines, empty `loop()`). `include/`, `lib/`, `test/` contain only PlatformIO README files. |
| Existing GPIO Assignments | None. |
| Installed Third-Party Libs | None (`.pio/libdeps/` absent; 33 built-in framework libraries available). |
| Baseline Build (`pio run`) | **SUCCESS** in `5.52 s` — RAM: `6.4%` (`21,032 / 327,680 B`), Flash: `17.8%` (`233,289 / 1,310,720 B`). |
| Host Environment | macOS; PlatformIO CLI at `~/.platformio/penv/bin/pio` (not on default `$PATH`); Node.js `v25.6.0`, npm `11.8.0`; workspace is not yet a Git repository. |

---

## 2. Architectural Principles

1. **Preserve & Extend**: Build directly on the existing PlatformIO Arduino-ESP32 `2.0.17` project while leveraging underlying ESP-IDF `4.4.7` FreeRTOS, mbedTLS, PCNT, TWDT, NVS, and HTTP/HTTPS server APIs where Arduino wrappers are insufficient.
2. **Safety-Critical Isolation**: Separate deterministic real-time sensing/control/safety (Core 1) from asynchronous networking, TLS, authentication, and web serving (Core 0).
3. **Hardware Abstraction First**: Keep all hardware-specific pin mappings in `include/board_config.h` and bus/peripheral drivers inside `lib/Board/` so domain logic compiles and tests natively on the host (`[env:native]`).
4. **Explainable Lightweight Intelligence**: Use bounded-memory statistical algorithms (EWMA, Welford rolling statistics, flow mass balance) that remain auditable, deterministic, and low-footprint on 320 KB RAM.
5. **Storage Isolation**: Separate immutable/replaceable static web dashboard assets from persistent operational data so `uploadfs` never wipes configuration, credentials, models, or history.

---

## 3. High-Level System Architecture

```mermaid
flowchart TB
    subgraph HW["Hardware & Field Interfaces"]
        LVL["Water-Level Sensors\n(Ultrasonic / Pressure / 4-20mA / Reed / Float / RS485)"]
        AUX["Auxiliary Sensors\n(Flow / AC V&I / Temp / Leak / Source / Overflow / Contactor FB)"]
        ACT["Actuators & Local UI\n(Pump Relay / Buzzer / LEDs / Buttons / Opt. Display & LoRa)"]
        BUS["External Buses\n(Ext ADC / RTC / FRAM / GPIO Expander)"]
    end

    subgraph HAL["Hardware Abstraction Layer (lib/Board + lib/Sensors)"]
        BOARD["Board HAL\n(GPIO, ADC1, I2C, SPI, UART, PCNT, Relay, WDT)"]
        DRIVERS["Universal Sensor Drivers\n(ISensor Interface)"]
    end

    subgraph CORE1["Core 1 — Deterministic Control & Safety Domain"]
        SMGR["SensorManager\n(Filtering, Calibration, Health, Fusion)"]
        SAFE["SafetyManager\n(Interlocks, Fault Latching, E-Stop)"]
        PUMP["PumpController FSM\n(Auto / Manual / Fallback Arbitration)"]
        PRED["PredictionEngine\n(EWMA Fill, Consumption, Virtual Level)"]
    end

    subgraph DATA["Persistence & Telemetry Layer"]
        STOR["StorageManager\n(NVS + datafs LittleFS + Opt. FRAM)"]
        TELE["Telemetry & Diagnostics\n(Thread-Safe Snapshot + Bounded Ring Buffer)"]
    end

    subgraph CORE0["Core 0 — Connectivity, Security & Web Domain"]
        CONN["ConnectivityManager\n(Wi-Fi STA/AP, mDNS, Future BLE & Firebase)"]
        AUTH["Authentication & RBAC\n(PBKDF2, Sessions, CSRF, Rate-Limit, Audit)"]
        WEB["WebServer\n(HTTPS REST API + Authenticated WS + webui LittleFS)"]
    end

    subgraph CLIENT["Client Browser (100% Local LAN / AP)"]
        UI["Preact + TS + Tailwind + Chart.js Dashboard\n(Animated SVG Tank, Controls, Analytics, Admin)"]
    end

    LVL & AUX & BUS --> BOARD --> DRIVERS --> SMGR
    SMGR --> SAFE
    SMGR --> PRED
    SAFE <--> PUMP
    PRED --> PUMP
    PUMP --> BOARD --> ACT
    SMGR & SAFE & PUMP & PRED --> TELE
    TELE --> STOR
    PRED <--> STOR
    AUTH <--> STOR
    CONN --> WEB
    AUTH <--> WEB
    TELE --> WEB
    WEB -- "Validated Command Queue" --> PUMP
    WEB <--> UI
```

---

## 4. Dual-Core FreeRTOS Task & Concurrency Architecture

ESP32 runs Wi-Fi/TCP-IP and BLE stacks primarily on **Core 0**. Placing TankView's control and safety pipeline on **Core 1** prevents TLS handshakes, PBKDF2 password hashing, or Wi-Fi reconnection bursts from delaying safety interlocks.

| Task | Core | Priority | Period / Trigger | Responsibilities | WDT |
|---|---|---|---|---|---|
| `SafetyTask` | Core 1 | 5 (Highest App) | 50 ms + ISR notify | Evaluates overflow, E-stop, dry-run, AC V/I, max-runtime, contactor feedback; can force immediate relay OFF | Yes |
| `SensorTask` | Core 1 | 4 | 100–250 ms | Samples active sensors via HAL, reads PCNT flow counters, runs filters/health checks, publishes `SensorSnapshot` | Yes |
| `ControlTask` | Core 1 | 3 | 250 ms | Runs `PumpController` FSM, drains `PumpCommandQueue`, ticks `PredictionEngine`, updates LEDs/buzzer | Yes |
| `StorageTask` | Core 0 | 2 | Event / 5–60 s batch | Persists dirty NVS configs, learned model checkpoints, history records, and audit entries (bounded flash wear) | No |
| `NetworkTask` | Core 0 | 2 | 500 ms + Wi-Fi events | Manages STA/AP state machine, reconnect backoff, mDNS, optional SNTP, future BLE/Firebase hooks | No |
| `WebServerTask` | Core 0 | 2 | Socket events | Serves gzipped static assets (`webui`), REST API, auth/RBAC/CSRF middleware, and WebSocket push | No |

### Concurrency & Real-Time Rules
- **Command Path**: Web API, physical buttons, and future BLE/cloud enqueue immutable `PumpCommand` structs into a bounded FreeRTOS queue (`PumpCommandQueue`, depth 8). `ControlTask` validates each command against `SafetyManager` before any state transition.
- **State Sharing**: Core 1 publishes a double-buffered or short-mutex-guarded `SystemStateSnapshot` struct (fixed-size POD, no heap pointers) consumed read-only by `Telemetry`, `WebServer`, and `StorageTask`.
- **Flash Write Stalls**: On ESP32, SPI flash writes temporarily suspend flash cache on both cores. Therefore:
  - Time-critical ISRs (flow meter pulses, emergency overflow interrupt) MUST reside in IRAM (`IRAM_ATTR`) and touch only DRAM variables.
  - `StorageTask` batches writes and never writes to flash during active pump relay switching transients.

---

## 5. Firmware Modular Layout (`include/` and `lib/`)

| Module | Location | Responsibility | Host-Testable (`native`) |
|---|---|---|---|
| **Config & Version** | `include/board_config.h`, `include/app_config.h`, `include/version.h` | Single source of truth for GPIO definitions, feature flags, buffer sizes, and semantic version | Yes |
| **Board** | `lib/Board/` | HAL interfaces (`IGpio`, `IAdc`, `IHx710Bus`, `IRelay`, `IClock`, `IWatchdog`, `IPulseCounter`, `II2cBus`, `IOptionalPeripheral`), ESP32 (`Esp32Adc`, `Esp32Hx710Bus`, `Esp32Relay`, `Esp32I2cBus`) & Mock HAL, `ButtonManager`, `IndicatorController` (`RED=33`, `GREEN=32`, `BUZZER=13`), `HardwareCapabilityRegistry`, `HardwareInitManager` | Interfaces + Managers + Mocks |
| **Display** | `lib/Display/` | `IGraphicalDisplay`, `St7567U8g2Display` (Surenoo 128×64 ST7567 I2C via U8g2 `1,024 B` framebuffer), `MockGraphicalDisplay`, `DisplayManager`, `IDisplayScreen`, `Phase2DemoScreen`, `Phase3SensorDemoScreen` | Yes (`MockGraphicalDisplay` + `DisplayManager`) |
| **MenuManager** | `lib/MenuManager/` | ST7567 128×64 interactive UI (`12` views: Home, Pump Status, Main Menu, Pump Control, Operating Mode, Sensor Settings, Primary/Secondary Select, Float Config, Context-Sensitive Pump Settings, Diagnostics, Confirmation) + provisional `SW1`/`SW2` bindings & `CHORD_SW1_SW2` priority software stop | Yes |
| **SignalProcessing** | `lib/SignalProcessing/` | Fixed-capacity `MedianFilter`, `MovingAverageFilter`, `EwmaFilter`, `StabilityDetector` (zero heap) | Yes |
| **TankModel** | `lib/TankModel/` | `TankConfiguration` & `TankModel` (vertical cylinder, rectangular, horizontal cylinder circular segment, custom lookup table; explicit depth % vs. volume %) | Yes |
| **Calibration** | `lib/Calibration/` | `ReedCalibrationTable` (variable steps, increasing/decreasing resistance, overlap/ordering validation) & `PressureCalibrationData` (2-point raw-to-Pa, hydrostatic $P/(\rho g)$, direct trapped-air depth table) | Yes |
| **Sensors** | `lib/Sensors/` | `IWaterLevelSensor` interface + concrete `FloatSwitchSensor` (`GPIO39`), `ResistiveReedSensor` (`GPIO36`), `PressureHx710Sensor` (`HX710B` `GPIO34`/`23`) + `TankSensorSimulator` | Yes (via Mock HAL) |
| **SensorManager** | `lib/SensorManager/` | Unified `SensorMeasurement` (`OptionalValue<T>`), `SensorSystemConfiguration` (factory default `FLOAT_SWITCH`), 9-state `SensorHealthTracker`, multi-resolution `SensorConsistencyEvaluator`, 24-entry `SensorEventQueue`, failover & sensorless state | Yes |
| **ConfigurationStorage** | `lib/ConfigurationStorage/` | Dual-slot A/B `DeviceConfigStore` (portable little-endian binary v2 + CRC32 + automatic Phase 4/5 `v1 -> v2` migrator), `SafetyMetadataStore` (persistent critical lockout & durable `ActiveSessionMarker` + idempotent `lastFinalizedSessionId`), legacy `IConfigurationStorage` compatibility | Yes (`MockKeyValueStore`) |
| **CalibrationStorage** | `lib/CalibrationStorage/` | Independent CRC32-protected binary calibration records for Float (`cal_flt`), Reed (`cal_reed`), and HX710B Pressure (`cal_pres`) with monotonic `calibrationRevision` counters preserved across sensor swaps | Yes (`MockKeyValueStore`) |
| **TimeService** | `lib/TimeService/` | Persisted `bootId`, rollover-safe monotonic timing, cross-boot separation, explicit `TimeValidity`/`TimeSource`, optional wall-clock sync hooks (no fabricated wall clock) | Yes (`MockKeyValueStore`) |
| **DataQuality** | `lib/DataQuality/` | Explicit `DataQuality` (`VALID`/`DEGRADED`/`INCOMPLETE`/`INVALID`/`SIMULATED`) & separated `timingEligible` vs. `volumetricEligible` flags | Yes |
| **HistoricalStorage** | `lib/HistoricalStorage/` | Portable 44B+payload+4B CRC32 `HistoricalRecordEnvelope` + JSON summary formatter, rotating `HistoricalLogFile` with partial-write tail repair, and codecs for Pump Sessions, Water Levels, Float Transitions, Consumption Observations, Faults & Safety Events | Yes (`MockFileSystem`) |
| **Statistics** | `lib/Statistics/` | 15-counter `OperationalStatistics` (commanded vs. verified runtime, periodic NVS checkpoints) and streaming `HistoricalAggregator` (rejects calendar modes when wall clock unsynced) | Yes |
| **LearningDataRepository** | `lib/LearningDataRepository/` | Read-only paginated streaming query interface for Phase 7 `PredictionEngine` (filters by sensor, config/calibration revision; strictly excludes `SIMULATED`) | Yes |
| **StorageManager** | `lib/StorageManager/` | Unified Phase 6 facade: `IKeyValueStore` (`NvsKeyValueStore`/`MockKeyValueStore`), `IFileSystem` (`LittleFsAdapter` with `formatOnFail=false` on `datafs` / `MockFileSystem`), 24-entry non-blocking RAM write queue, 30s batch flush, retention/rotation, selective resets, cloud sync checkpoint, `StorageTelemetrySnapshot` | Yes |
| **SensorConfiguration** | `lib/SensorConfiguration/` | Centralized `SensorConfigurationService` gateway executing the 15-step transactional safe sensor switching lifecycle, rollback on failure, per-sensor calibration preservation, corruption recovery, and `factoryReset()` | Yes |
| **Safety** | `lib/Safety/` | Core `ISafetyAuthorizer` interface + Phase 4 `ProductionSafetyAuthorizer` & `SimulationSafetyAuthorizer` (backwards-compatible with Phase 5 `SafetyManager`) | Yes |
| **FaultManager** | `lib/FaultManager/` | Structured `FaultRecord` (18 fields + simulated tag), 50+ `FaultCode` catalog across 10 categories, decoupled severity/confidence, non-weakening `FaultResponsePolicyTable`, active[16] vs. history[24], rate-limited 32-entry `SafetyEventLog` | Yes |
| **SystemHealth** | `lib/SystemHealth/` | `SystemResetReason`, `Esp32SystemHealthProvider` (`esp_reset_reason()`, heap watermarks) & `MockSystemHealthProvider`, `SystemHealthMonitor` (loop microsecond profiling, missed deadlines, conditional `Esp32Watchdog` feeding, Phase 6 interrupted-session hook) | Yes (`MockSystemHealthProvider`) |
| **PumpDiagnostics** | `lib/PumpDiagnostics/` | Resolution-aware `FillingProgressEvaluator`, future-ready `IDryRunEvidenceProvider` (`UnavailableDryRunProvider` default), and `IPumpFeedbackProvider` (`UnavailablePumpFeedbackProvider` default) | Yes |
| **SafetyManager** | `lib/SafetyManager/` | Centralized Phase 5 supervisor implementing `ISafetyAuthorizer`; 7 `SafetyState`s, `SafetyDecision`, immediate deactivation callback, sensor/overflow/filling/runtime/feedback/health supervision, `PredictiveSafetyInterface` (disabled), read-only `SafetyTelemetrySnapshot` | Yes |
| **PumpController** | `lib/PumpController/` | Sole relay authority; deterministic 9-state FSM, `PumpMode` separation, priority `PumpCommandQueue`, 18 stop reasons, 16-entry `PumpSessionHistory`, sensor-specific control strategies (Float/Reed/Pressure/Sensorless), anti-short-cycle cooldown, runtime/daily/hourly limits, `IPredictionAdvisor` hook | Yes |
| **Diagnostics** | `lib/Diagnostics/` | `SensorSerialDiagnostics` (rate-limited structured serial output distinguishing `MEASURED` vs. `SIMULATED`); future MCU/pump degradation metrics | Yes |
| **LearningModels** | `lib/LearningModels/` | Pure C++11 zero-heap `OnlineStatistics` (Welford, EWMA, 16-sample Median/MAD, drift slope), `FillingDurationModel` (4-bucket grouped), `FillingRateModel` (pressure continuous & reed intervals), `FloatCycleModel` (first-class factory default, zero fabricated `%`), `ConsumptionModel` (pump-OFF depletion + optional `24h×2` time buckets) | Yes |
| **LearningDataValidation** | `lib/LearningDataValidation/` | `LearningDataValidator` enforcing separate eligibility per model, config/calibration compatibility, and strict `SIMULATED` exclusion in production | Yes |
| **Estimation** | `lib/Estimation/` | `WaterLevelEstimator` (water-balance + uncertainty growth + `UNKNOWN` transition + sensor recovery reconciliation), `TimeToFullEstimator`, `TimeToRefillEstimator` | Yes |
| **PredictionEvaluation** | `lib/PredictionEvaluation/` | Strict chronological walk-forward `PredictionEvaluator` (MAE, RMSE, mean signed error, normalized MAE %, prediction interval coverage %) | Yes |
| **ModelPersistence** | `lib/ModelPersistence/` | Dual-slot A/B portable little-endian binary + CRC32 `ModelPersistenceService` in LittleFS `datafs` (`/models/pred_a.bin`, `pred_b.bin`) + compact NVS header (`tv_pred`) | Yes (`MockFileSystem`) |
| **PredictionEngine** | `lib/PredictionEngine/` | Centralized coordinator (`PredictionConfidenceEvaluator`, `PredictiveRecommendationRecord`, `PredictionTelemetrySnapshot`, anomaly flags, `IPredictionAdvisor` — zero relay/pump write access) | Yes |
| **TaskManagement** | `lib/TaskManagement/` | Approved 5-task ESP32 dual-core FreeRTOS layer (`ControlSafety` Core 1; `Prediction`/`Storage`/`Network`/`DisplayUI` Core 0), lock-ordered `InterCoreHub` (incl. `NetworkCommandQueue`, `NetworkEventQueue`, zero-secret `NetworkTelemetrySnapshot`), `TaskDiagnosticsTracker`, safe init-failure fallback | Yes (Host Driver) |
| **Simulation** | `lib/Simulation/` | Deterministic seeded `PredictiveSimulator` covering 10+ multi-cycle scenarios strictly tagged `DataQuality::SIMULATED` | Yes |
| **DeviceIdentity** | `lib/DeviceIdentity/` | MAC-derived `TV-XXXXXX` ID, RFC-1123 hostname validation, AP SSID (`TankView-XXXXXX`), Phase 19 `cloudRegistrationId` hook (never an auth secret) | Yes |
| **NetworkCredentials** | `lib/NetworkCredentials/` | Dual-slot A/B portable binary + CRC32 `NetworkConfigStore` (`tv_net/net_a`, `net_b`), per-device CSPRNG 10-char WPA2 AP secret (`tv_net/ap_sec`), strict SSID/WPA2 validation, network-only reset | Yes (`MockKeyValueStore`) |
| **WiFiManager** | `lib/WiFiManager/` | Centralized non-blocking Wi-Fi state machine (independent STA/AP tracking, 7-level `NetworkAvailability`, async rate-limited scan, bounded exponential backoff halting on `AUTH_FAILED`, 12 validated commands) over `IWiFiDriver` (`Esp32WiFiDriver` / `MockWiFiDriver`) | Yes (`MockWiFiDriver`) |
| **Provisioning** | `lib/Provisioning/` | `ProvisioningSession` (CSPRNG 16-hex token, constant-time compare, `600 s`/`300 s` timeouts, `10/min` rate limiter), 12-step verify-before-commit `ProvisioningManager`, and compact zero-framework `CaptivePortal` (`esp_http_server` Core 0 + UDP:53 DNS + `192.168.4.1` fallback; zero pump endpoints) | Yes |
| **NetworkDiscovery** | `lib/NetworkDiscovery/` | `MdnsService` (`IMdnsProvider`: `Esp32MdnsProvider` / `MockMdnsProvider`) advertising `<hostname>.local`, `-2` conflict suffixing, and Phase 9 `_http._tcp` hooks | Yes (`MockMdnsProvider`) |
| **WebServer** | `lib/WebServer/` | *(Phase 9–11 Implemented)* Core 0 `Esp32HttpServerTransport` (`esp_http_server`/`esp_https_server` + native `CONFIG_HTTPD_WS_SUPPORT` + Phase 11 strict `Content-Security-Policy` on HTML), `WebServerManager`, `ApiRouter` + `ApiDataRoutes` + `ApiAuthRoutes` (63 `/api/v1` endpoints), `WebSocketManager` (`/ws/v1`, 16 topics, `<= 4` clients), `CommandGateway`, `StaticFileServer` (`webui` read-only), `SecurityMiddleware`, `RateLimiter`, `JsonCodec` | Yes (`MockHttpTransport`) |
| **Authentication** | `lib/Authentication/` | *(Phase 10 Implemented)* `AuthenticationManager` + Core 0 `AuthWorker` queue, `LocalAuthProvider`, `PasswordHasher` (PBKDF2-HMAC-SHA256, `50,000` iter, hardware SHA), `PasswordPolicy` (`15–64` char), dual-slot A/B CRC32 `CredentialStore` (`tv_auth`), `UserManager` (`<= 8`), `SessionManager` (`<= 8` RAM-only), `AuthorizationManager` (4 roles × 22 perms), `CsrfProtection`, `LoginRateLimiter`, `PhysicalAuthorizationService`, `SecurityAuditService`, `TransportSecurityManager` (`DEC-SEC-01` fail-closed) | Yes |
| **TelemetryService** | `lib/TelemetryService/` | *(Phase 9 Implemented)* Aggregates Core 1/Core 0 `InterCoreHub` snapshots into `AggregatedTelemetrySnapshot` + coalesced `TelemetryPublishMask` | Yes |
| **Web Dashboard** | `dashboard/` -> `data/www/` | *(Phases 11–12 Implemented)* 100% offline Preact + strict TypeScript + Vite + Tailwind v4 + Preact Signals SPA (`55.79 KiB` gzipped, `12.45%` of isolated `448 KiB` `webui` LittleFS partition), hash router (18 routes), Light/Dark/System theme, 28 accessible UI components, Login/Setup/Recovery, RBAC, geometry-aware `AnimatedTank` (Vertical/Rectangular/Horizontal/Custom), dedicated Float/Reed/Pressure/Advisory views, `PumpVisualization` + `WaterFlowPipe`, pure-SVG `LiveWaterLevelChart` (`180`-sample bounded buffer) & `FloatTransitionTimeline`, bounded manual `PumpControlPanel`, `FaultAlertBanner`, 24-scenario dev mock simulator stripped from prod builds. See [frontend-architecture.md](frontend-architecture.md) and [animated-tank-visualization.md](animated-tank-visualization.md). | Yes (Vitest + happy-dom) |

### Future Phase 9 Embedded Web Server & Phase 10 Security Integration Boundary

Phase 8 deliberately leaves **zero** operational/pump REST endpoints exposed while preparing clean integration points for Phases 9–10 on Core 0:

```mermaid
flowchart LR
    subgraph P8["Phase 8 Implemented (Core 0 — NetworkTask)"]
        WM["WiFiManager\n(STA/AP/IP/Availability)"]
        MDNS["MdnsService\n(advertiseHttpService Hook)"]
        CP["CaptivePortal\n(esp_http_server Lifecycle — Active ONLY During Provisioning)"]
        ID["DeviceIdentityService\n(TV-XXXXXX / Hostname)"]
        IPC["InterCoreHub\n(Control/Network/Storage/Prediction Snapshots + Cmd Queues)"]
    end

    subgraph P9["Phase 9 Planned (Core 0 — Embedded Web & WS Server)"]
        HTTP["TankView WebServer\n(Reuses esp_http_server on Core 0 When STA/Local AP Active)"]
        REST["REST API (/api/v1/status, sensors, pump, history, network)"]
        WS["WebSocket Telemetry Hub (Subscribes to InterCoreHub Snapshots)"]
        WEBUI["Static Gzipped Assets (webui 448 KiB LittleFS Partition)"]
    end

    subgraph P10["Phase 10 Planned (Authentication & RBAC)"]
        AUTH["PBKDF2-HMAC-SHA256 + CSPRNG Sessions + RBAC + CSRF + Audit"]
    end

    WM -- "STA_GOT_IP / AP_LOCAL_ACTIVE\n(Portal Stopped)" --> HTTP
    MDNS -- "_http._tcp TXT (id, fw)" --> HTTP
    ID --> REST & MDNS
    CP -. "Mutually Exclusive Port 80 Lifecycle" .- HTTP
    IPC <--> REST & WS
    AUTH --> REST & WS
    WEBUI --> HTTP
```

---

## 6. Hardware Abstraction & Electrical Interface Architecture

> **GPIO Policy (Phase 3 Updated)**: Confirmed TankView V2 GPIOs are locked in `include/board_config.h`: `REED_SENSOR_PIN = 36` (ADC1), `FLOAT_SWITCH_PIN = 39` (ext. pull), `PRESSURE_DATA_PIN = 34` / `PRESSURE_CLK_PIN = 23` (`HX710B`, isolated from I2C), `LCD_SDA_PIN = 21` / `LCD_SCL_PIN = 22` (`100 kHz` I2C), `PUMP_RELAY_PIN = 25` (locked OFF through Phase 3), `BUZZER_PIN = 13`, `RED_LED_PIN = 33`, `GREEN_LED_PIN = 32`, `SW1_PIN = 26`, `SW2_PIN = 27`. See [hardware-specification.md](hardware-specification.md), [board-configuration.md](board-configuration.md), and [universal-sensor-management.md](universal-sensor-management.md).

### ESP32 Electrical Constraints
- **Logic Voltage**: Strictly `3.3 V` max on all ESP32 pins (NOT 5 V tolerant).
- **ADC1 vs. ADC2**: ESP32 **ADC2** cannot be used reliably when Wi-Fi is active. All internal analog channels MUST use **ADC1** (GPIO 32–39) or an external I2C/SPI ADC (recommended: **ADS1115** 16-bit I2C ADC for 4–20 mA, 0–10 V, hydrostatic, and AC monitoring).
- **Reserved / Sensitive Pins**: GPIO 6–11 are tied to internal SPI flash (never use). GPIO 34–39 are input-only with no internal pull-ups/pull-downs. Strapping pins (GPIO 0, 2, 5, 12, 15) must never be driven to conflicting boot states; relay drivers must have external pull-downs so pumps cannot glitch ON during boot.

### Sensor & Peripheral Interface Matrix

| Peripheral Class | Electrical Signal | Conditioning & Protection Requirements | MCU Interface |
|---|---|---|---|
| Ultrasonic (JSN-SR04T / A02YYUW) | 3.3 V / 5 V UART or Trig/Echo | Level shifter if 5 V Echo/TX; ESD TVS on cable; waterproof transducer for humid tank headspace | UART or GPIO/RMT |
| Float Switches / Discrete Reed / Overflow / Leak / Source | Dry contact (NO/NC) | 12–24 V wetting voltage (optional for long cable runs) via optocoupler OR 3.3 V external pull-up + RC debounce + TVS | Opto-isolated GPIO / Expander |
| Resistive Reed Ladder | Analog resistance divider | Precision reference resistor, RC low-pass filter, 3.3 V clamp diode | Ext. ADC / ADC1 |
| Hydrostatic / Analog Pressure / Capacitive | 0.5–4.5 V or 0–5 V analog | Precision resistor divider + op-amp buffer + 3.3 V Schottky/Zener clamp + RC filter | Ext. ADC (preferred) / ADC1 |
| Conductive Water Probes | Low-voltage AC / bipolar pulsed | **Mandatory** AC/pulsed excitation (prevents probe electrolysis & mineral plating) + capacitive coupling + comparator/optocoupler | Pulsed GPIO + Isolated Input |
| Industrial 4–20 mA Loop | 12–24 V loop current | Precision `120 Ω` or `150 Ω` 0.1% shunt resistor (0.48–2.4 V or 0.6–3.0 V), loop-fault detection (< 3.6 mA open, > 21 mA short), TVS + optional galvanic isolator | Ext. ADC (ADS1115) |
| Industrial 0–10 V Sensor | 0–10 V analog | Precision voltage divider (e.g., 3.3:1) + op-amp buffer + over-voltage clamp | Ext. ADC (ADS1115) |
| RS485 / Modbus RTU | Differential A/B | Isolated RS485 transceiver (e.g., MAX3485/ADM2483), 120 Ω termination, SMBJ TVS surge array, DE/RE flow control | UART2 + GPIO DE/RE |
| Inlet / Outlet Flow Meters | Open-collector Hall pulse (5–24 V) | Pull-up + level shift/optocoupler + RC spike filter | Hardware PCNT / IRAM ISR |
| AC Current Monitoring | CT (e.g., SCT-013) or Hall (ACS712/ZMCT103C) | Burden resistor + mid-rail bias (1.65 V) + RMS sampling or dedicated energy IC (HLW8032/ADE7953) with reinforced mains isolation | Ext. ADC / SPI / UART |
| AC Voltage Monitoring | Isolated transformer (ZMPT101B) or energy IC | Reinforced galvanic isolation (>= 2.5 kVrms), surge protection, calibration trim | Ext. ADC / SPI / UART |
| Water & Pump Temperature | 1-Wire (DS18B20) or NTC/PT1000 | 4.7 kΩ pull-up + TVS on 1-Wire; stainless waterproof probe | 1-Wire GPIO / Ext. ADC |
| Pump Relay & Contactor Output | 3.3 V logic -> Driver -> Relay -> AC Contactor | Opto-isolated relay driver, external GPIO pull-down (boot OFF), flyback diode on DC coil, RC snubber/MOV on AC contactor, series hardware overflow float cutout | Dedicated Fail-Safe GPIO |
| Contactor Feedback | Auxiliary NO/NC contact or AC sense | Galvanically isolated input to verify actual contactor closure vs. command | Isolated GPIO |
| External ADC / RTC / FRAM / Expander | I2C (3.3 V) or SPI (3.3 V) | 2.2–4.7 kΩ I2C pull-ups, bus-lockup recovery (9 clock pulses), coin-cell backup on RTC (DS3231) | I2C0 (shared) / VSPI |
| Local UI (Surenoo 128×64 ST7567 LCD, SW1/SW2 Buttons, Buzzer, LEDs, Opt. LoRa) | 3.3 V I2C (verify module VCC/pull-ups!) + active-low GPIO | Confirmed **Surenoo 2.2" 128×64 ST7567** monochrome blue-backlight I2C LCD (`SDA=GPIO21`, `SCL=GPIO22`, `100 kHz`, U8g2 full 1,024 B framebuffer; NOT HD44780); verify 3.3 V logic compatibility & 4.7 kΩ pull-ups; confirmed `SW1=GPIO26`, `SW2=GPIO27` with software debounce | Dedicated LCD I2C (`GPIO21`/`22`), `GPIO26`/`27`, SPI (opt. LoRa) |

---

## 7. Pump Control State Machine & Safety Architecture

```mermaid
stateDiagram-v2
    [*] --> BOOT_SAFE_OFF
    BOOT_SAFE_OFF --> IDLE: Self-test OK & No Critical Faults
    BOOT_SAFE_OFF --> FAULT_LOCKOUT: Critical Fault Present

    IDLE --> PRE_START_CHECK: Auto Low Trigger / Manual Cmd / Fallback Trigger
    PRE_START_CHECK --> PUMPING_AUTO: Safety OK (Auto Mode)
    PRE_START_CHECK --> PUMPING_MANUAL: Safety OK (Manual Mode)
    PRE_START_CHECK --> PUMPING_FALLBACK: Safety OK & Fallback Authorized
    PRE_START_CHECK --> FAULT_LOCKOUT: Critical Safety Veto
    PRE_START_CHECK --> IDLE: Recoverable Inhibit (e.g. Cooldown / Quiet Hours)

    PUMPING_AUTO --> COOLDOWN: High Level Reached / Mode Stop
    PUMPING_MANUAL --> COOLDOWN: Target/Timer Reached / Stop Cmd
    PUMPING_FALLBACK --> COOLDOWN: Conservative Runtime Cap / Stop Cmd

    PUMPING_AUTO --> FAULT_LOCKOUT: Critical Safety Trip
    PUMPING_MANUAL --> FAULT_LOCKOUT: Critical Safety Trip
    PUMPING_FALLBACK --> FAULT_LOCKOUT: Critical Safety Trip

    COOLDOWN --> IDLE: Cooldown Timer Expired
    COOLDOWN --> FAULT_LOCKOUT: Welded Contactor / Critical Fault

    FAULT_LOCKOUT --> IDLE: Safe Condition Restored + Authorized Ack
    BOOT_SAFE_OFF --> EMERGENCY_STOP: Hardware E-Stop / Overflow
    IDLE --> EMERGENCY_STOP: Hardware E-Stop / Overflow
    PUMPING_AUTO --> EMERGENCY_STOP: Hardware E-Stop / Overflow
    PUMPING_MANUAL --> EMERGENCY_STOP: Hardware E-Stop / Overflow
    PUMPING_FALLBACK --> EMERGENCY_STOP: Hardware E-Stop / Overflow
    EMERGENCY_STOP --> FAULT_LOCKOUT: E-Stop Cleared (Requires Ack)
```

### Safety Veto Hierarchy (Highest to Lowest)
1. **Hardware Interlocks** (wired outside software): Series mechanical overflow float, MCB/RCD, thermal overload relay.
2. **Critical Software Interlocks** (immediate OFF + `FAULT_LOCKOUT`): Independent overflow digital input, E-stop, welded contactor, severe AC over/under-voltage, over-current, motor over-temperature, water leakage (when configured as trip), repeated dry-run.
3. **Operational Guards** (stop + `COOLDOWN` or `WARNING`): Primary sensor fault (triggers fallback evaluation or safe stop), single dry-run with auto-retry backoff (if enabled), max continuous runtime limit, anti-short-cycle cooldown.
4. **Control Commands**: Auto hysteresis, authenticated Manual start/stop, restricted Predictive Fallback.

---

## 8. Predictive Intelligence Engine Architecture

Designed as pure, deterministic, host-testable C++ inside `lib/PredictionEngine/` using fixed-size memory (< 4 KB RAM):

1. **Fill-Rate Learner**:
   - Tracks effective fill rate $R_{\text{fill}}$ (L/min and %/min) during validated normal pumping sessions where the primary sensor is healthy and monotonic.
   - Updates via EWMA ($\alpha \in [0.1, 0.25]$) and Welford's online variance to compute standard deviation $\sigma_{\text{fill}}$.
   - Rejects outlier sessions (e.g., high concurrent consumption or interrupted cycles) using a configurable $z$-score / IQR gate.
2. **Consumption Profiler**:
   - Maintains 24 hourly buckets × 2 day-types (weekday / weekend) = 48 lightweight EWMA + variance structs (only ~768 bytes RAM + NVS/FRAM persistence).
   - Updated from observed tank level drops during non-pumping intervals and/or outlet flow meter totals.
3. **Predicted Pumping Duration**:
   - Estimates net fill rate $R_{\text{net}}(h) = \max(R_{\text{fill}} - R_{\text{cons}}(h), R_{\min})$.
   - Remaining time to target volume: $T_{\text{full}} = \frac{V_{\text{target}} - V_{\text{current}}}{R_{\text{net}}(h)}$, paired with a confidence interval derived from $\sigma_{\text{fill}}$ and $\sigma_{\text{cons}}(h)$.
4. **Virtual Water-Level Estimator**:
   - Integrates flow balance from last trusted measured level $V(t_0)$:
     $$V_{\text{est}}(t) = \operatorname{clamp}\!\left(V(t_0) + \int_{t_0}^{t} (Q_{\text{in}} - Q_{\text{out}})\,dt,\; 0,\; V_{\text{cap}}\right)$$
   - When outlet flow meter is absent, substitutes learned hourly consumption $R_{\text{cons}}(h)$ and increases uncertainty $\sigma_V(t)$ faster over elapsed time $\Delta t$.
   - Every level report includes an explicit enum: `LevelSource::MEASURED` vs. `LevelSource::ESTIMATED`, plus `confidencePct` (`0–100%`) and `uncertaintyPct` (`±%`).
5. **Anomaly & Pump Degradation Detection**:
   - Monitors rolling trend of $R_{\text{fill}}$ (and `L/min per Amp` when AC current sensor is fitted).
   - Flags `PUMP_DEGRADATION_WARNING` when rolling fill efficiency drops > 20% below baseline across $N$ consecutive cycles, or flags `POSSIBLE_LEAK` when off-peak idle consumption exceeds $\mu + 3\sigma$.
6. **Restricted Predictive Fallback Policy**:
   - Activates ONLY when primary sensor is faulted AND administrator has enabled fallback AND confidence is above minimum threshold AND corroborating safety sensors (independent overflow, plus flow or current monitor) are healthy.
   - Caps pump runtime to $\min(k \cdot T_{\text{full}},\; T_{\text{fallback\_max}},\; T_{\text{hard\_max}})$ (e.g., $k = 0.80$) so fallback never aims for 100% blind fill.

---

## 9. Storage, Partition & `uploadfs` Preservation Architecture

### Active Approved 4 MB Partition Table (Phase 6 — `partitions/tankview_4mb.csv`)
Approved under `DEC-HW-02` (Option A) and active in `platformio.ini` (`board_build.partitions = partitions/tankview_4mb.csv`, `board_build.filesystem = littlefs`):

| Partition | Type | Subtype | Offset | Size | Purpose & Isolation Role |
|---|---|---|---:|---:|---|
| `nvs` | `data` | `nvs` | `0x00009000` | `32 KiB` | Dual-slot config, 3 calibrations, safety lockout metadata, active-session marker, counters, future Wi-Fi/auth |
| `otadata` | `data` | `ota` | `0x00011000` | `8 KiB` | Standard OTA slot selector |
| `app0` | `app` | `ota_0` | `0x00020000` | `1,472 KiB` | Primary firmware slot (`+192 KiB` headroom vs. default) |
| `app1` | `app` | `ota_1` | `0x00190000` | `1,472 KiB` | Secondary OTA slot |
| `webui` | `data` | `spiffs` | `0x00300000` | `448 KiB` | Dedicated LittleFS partition for future gzipped Preact dashboard (`uploadfs` target) |
| `datafs` | `data` | `spiffs` | `0x00370000` | `512 KiB` | Dedicated LittleFS partition for persistent history (`/history/`, `/metadata/`, `/models/`); **immune to `uploadfs`**, mounted with `formatOnFail = false` |
| `coredump` | `data` | `coredump` | `0x003F0000` | `64 KiB` | Preserved crash diagnostics (`4,096 KiB` exact total) |

*(Replaced the Phase 1 `ARDUINO_PARTITION_default` layout where a single `spiffs` partition risked `uploadfs` wiping operational history.)*

### Storage Tiering & `uploadfs` Data Safety Strategy
To guarantee that updating dashboard assets (`pio run -t uploadfs`) NEVER erases operational records:
1. **Tier 1 — NVS (`Preferences`)**: Device config, sensor calibration, RBAC user credentials (PBKDF2 salts/hashes), security state, and compact learned prediction parameters. Never touched by `uploadfs`.
2. **Tier 2 — External FRAM (Optional Hardware)**: High-frequency write state (cumulative runtime, flow totals, cycle counters, last trusted volume) — virtually infinite write endurance (> $10^{12}$ cycles) and immune to flash erase stalls.
3. **Tier 3 — Dedicated `datafs` LittleFS Partition**: Bounded circular logs for time-series analytics history, fault logs, and security audit logs. Mounted separately from web assets and **never overwritten** by `uploadfs`.
4. **Tier 4 — Dedicated `webui` LittleFS Partition**: Read-only-at-runtime static gzipped Preact dashboard assets built from `data/` and flashed by `uploadfs`.

### Proposed Partition Options (Requires User Approval Before Editing `platformio.ini`)

- **Option A — Retain 4 MB Flash (`partitions/tankview_4mb.csv`)**:
  - `nvs`: `32 KiB`, `otadata`: `8 KiB`, `app0`: `1,536 KiB`, `app1`: `1,536 KiB`, `webui` (LittleFS, target of `uploadfs`): `512 KiB`, `datafs` (LittleFS, persistent logs): `384 KiB`, `coredump`: `64 KiB` (total `4,072 KiB` fits inside `4,096 KiB` after `0x9000` bootloader/table).
  - Requires **NimBLE** (not Bluedroid) in Phase 15 to keep firmware within `1,536 KiB`.
- **Option B — Upgrade Production Hardware to 8 MB or 16 MB Flash (e.g., ESP32-WROOM-32E-N8/N16 or ESP32-S3-N8R2/N16R8)**:
  - Allows `2,048 KiB` × 2 OTA slots, `1,024 KiB` `webui`, `2,048+ KiB` `datafs`, `64 KiB` `nvs`, and optional PSRAM for comfortable concurrent TLS + BLE + Firebase headroom.

---

## 10. Web Server, Security & Authentication Architecture

### Embedded HTTP/HTTPS & WebSocket Strategy on Arduino-ESP32 `2.0.17`
- **Recommended Production Server**: ESP-IDF native **`esp_https_server`** (`esp_https_server.h`, already present in the installed SDK headers) with TLS 1.2+ (mbedTLS) and WebSocket support (`httpd_ws_*`).
  - *Phase 9 Pre-Check Required*: Verify whether `CONFIG_HTTPD_WS_SUPPORT` is enabled in Arduino-ESP32 `2.0.17`'s precompiled `sdkconfig.h`. If disabled in the precompiled Arduino static library, evaluate either (a) HTTPS REST via `esp_https_server` + Server-Sent Events (SSE) / dedicated TLS WebSocket library, or (b) `psychicHttp` / custom `esp_https_server` shim.
- **Concurrency Cap**: Limit simultaneous TLS connections to `2–3` sockets (each TLS socket consumes ~35–45 KB RAM on ESP32 without PSRAM) and enforce aggressive idle keep-alive timeouts (15–30 s).

### HTTPS Certificate & Browser Trust Strategy (Offline LAN)
Because the device operates on private LAN IPs (`192.168.x.x`) and mDNS (`tankview-<id>.local`) without public internet, public ACME/Let's Encrypt certificates cannot be issued directly to private IPs. Recommended approach:
1. Generate a **Sightek Local Device Root CA** (or per-site CA) kept offline, and issue a unique device leaf certificate with Subject Alternative Names (`DNS:tankview-<id>.local`, `IP:192.168.4.1`, and configurable LAN IP) stored in protected flash/NVS.
2. Provide a one-click downloadable Root CA certificate + documented trust installation guide for Android, iOS, macOS, and Windows browsers so technicians/users see a clean trusted HTTPS padlock without browser warnings.
3. For initial AP commissioning before CA install, document explicit SHA-256 certificate fingerprint verification (Trust-On-First-Use) displayed on the device label/serial/optional OLED.

### Authentication & Authorization Pipeline
- **Unique Initial Credentials**: Manufacturing/first-boot provisioning generates a unique initial admin password derived from device hardware entropy (never hardcoded in source) and sets `mustChangePassword = true`.
- **Password Hashing**: `mbedtls_pkcs5_pbkdf2_hmac` with SHA-256, 16-byte CSPRNG salt, constant-time hash comparison (`sodium_memcmp` / constant-time loop). Executed strictly on Core 0 so Core 1 control is unaffected.
- **Sessions & Cookies**: 32-byte random token (`esp_fill_random`), stored server-side in a bounded session table (max 6 active sessions) with `HttpOnly; Secure; SameSite=Strict` cookie + separate CSRF token validated via `X-CSRF-Token` header on all mutating endpoints.
- **WebSocket Auth**: Validate session cookie (or short-lived single-use WS ticket issued over authenticated REST) during the HTTP Upgrade handshake; terminate unauthorized upgrades immediately.
- **Rate Limiting**: Per-IP and per-account token bucket / exponential backoff lockout (e.g., 5 failed attempts -> 60 s, escalating up to 15 min), logged to the audit log.
- **Physical Password Recovery**: Dedicated hardware button held for 10 seconds (with LED/buzzer countdown) clears lockout and resets admin password to a freshly generated one-time recovery secret, logged in the persistent audit log.

---

## 11. Embedded Web Dashboard & Build Pipeline Architecture

- **Stack**: Preact + TypeScript (`strict: true`) + Vite + Tailwind CSS + Chart.js (tree-shaken components only) + Lucide icons (`lucide-preact`).
- **Testing**: Vitest (unit/component tests) + Playwright (responsive layout, auth flows, tank animation, mock telemetry E2E).
- **Zero External Requests**: Self-hosted or system font stack; zero CDN imports; strict Content-Security-Policy (`default-src 'self'`).
- **Mock-First Architecture**: `dashboard/src/services/` defines an `ApiClient` & `TelemetryStream` interface with two implementations:
  - `MockTransport` (Phases 11–13): physics-based simulated tank, pump, sensors, faults, and auth flows.
  - `Esp32Transport` (Phase 14+): live REST + WebSocket client against ESP32.
- **Build & Packaging Script (`scripts/build_dashboard.mjs`, Phase 14)**:
  1. Runs `npm run build` in `dashboard/`.
  2. Gzips `.html`, `.js`, `.css`, `.svg`, `.json` assets with maximum compression and removes uncompressed duplicates where appropriate.
  3. Cleans only web-asset files in `data/` (preserving any non-web metadata if present).
  4. Validates total compressed size against the `webui` LittleFS partition budget (hard fail if > 80% of partition to leave LittleFS metadata/wear margin).
  5. Emits a clear per-file size report and exit code.

---

## 12. Recommended Dependencies

> **Note**: No dependencies are added in Phase 1. The list below will be introduced incrementally in their respective phases after approval.

### Firmware (`platformio.ini` — Arduino-ESP32 `2.0.17` Compatible)
| Dependency | Phase | Status | Rationale |
|---|---|---|---|
| Built-in `LittleFS`, `Preferences`, `WiFi`, `ESPmDNS`, `Wire`, `SPI`, `mbedtls`, `esp_https_server`, `freertos` | 2–10 | Built-in | Zero external dependency footprint; native SDK stability |
| `olikraus/U8g2 @ 2.36.18` | 2 | **Added & Pinned** | Full-framebuffer ST7567 128×64 I2C monochrome graphical LCD support (replaces HD44780/LiquidCrystal_I2C) |
| `bblanchon/ArduinoJson @ ^7.1.0` (or `^6.21.5`) | 9 | Planned | Deterministic, low-fragmentation JSON serialization/deserialization for REST & WebSocket |
| `h2zero/NimBLE-Arduino @ ^1.4.2` | 15 | Planned | Saves ~300–400 KiB flash and ~60 KiB RAM vs. built-in Bluedroid BLE |
| `milesburton/DallasTemperature` + `OneWire` (if DS18B20 chosen) | 3 | Conditional | Only if 1-Wire temperature sensors are selected in hardware |
| `throwtheswitch/Unity @ ^2.6.1` (`[env:native]`) | 2+ | **Active** | Host-side and on-target firmware unit testing |

### Dashboard (`dashboard/package.json` — Phase 11+)
- Runtime: `preact`, `preact-router` (or lightweight router), `chart.js`, `lucide-preact`
- Dev/Build: `typescript`, `vite`, `@preact/preset-vite`, `tailwindcss`, `postcss`, `autoprefixer`, `vitest`, `@testing-library/preact`, `@playwright/test`

---

## 13. Identified Technical Risks & Mitigations

| ID | Risk | Severity | Mitigation |
|---|---|---|---|
| **RISK-01** | **4 MB Flash OTA Slot Overflow** (`app0`/`app1` = 1,280 KiB default) when combining Wi-Fi + HTTPS/TLS + WS + BLE + Firebase | **High** | Use NimBLE instead of Bluedroid; avoid bloated Arduino wrapper libs; approve custom partition table (`1,536 KiB` OTA slots) or upgrade production module to 8 MB / 16 MB flash. |
| **RISK-02** | **320 KB RAM Exhaustion (No PSRAM)** under concurrent HTTPS/TLS + BLE + WebSocket traffic | **High** | Cap concurrent TLS sessions to 2–3; use static/bounded buffers; run BLE and Wi-Fi with coexistence discipline; monitor free heap & stack watermarks continuously in `Diagnostics`. |
| **RISK-03** | **`uploadfs` Wiping Persistent Data** on single default `spiffs` partition | **High** | Store config/auth/model in NVS; separate `webui` and `datafs` LittleFS partitions in custom partition table before Phase 9/14. |
| **RISK-04** | **`CONFIG_HTTPD_WS_SUPPORT` Availability** in Arduino-ESP32 `2.0.17` precompiled `esp_https_server` | **Medium** | Verify `sdkconfig.h` flag prior to Phase 9; prepare fallback (HTTPS REST + SSE or TLS-capable WS library) if disabled in precompiled binary. |
| **RISK-05** | **ESP32 ADC2 Conflict with Wi-Fi & ADC Nonlinearity** | **High** | Mandate ADC1-only (GPIO 32–39) for internal analog inputs and prefer external 16-bit I2C ADC (ADS1115) for industrial 4–20 mA / 0–10 V / pressure channels. |
| **RISK-06** | **SPI Flash Write Stalls Blocking Real-Time Safety** | **Medium** | Keep safety/flow ISRs in `IRAM_ATTR`; batch non-critical writes on Core 0 `StorageTask`; offload high-frequency counters to optional external FRAM. |
| **RISK-07** | **Browser TLS Warnings on Local LAN / AP** | **Medium** | Implement local CA trust workflow + clear setup instructions; document TOFU fingerprint verification for initial AP onboarding. |
| **RISK-08** | **Arduino-ESP32 `2.0.17` (ESP-IDF 4.4) Aging Ecosystem** | **Low-Med** | Pin exact library versions tested on Arduino-ESP32 2.0.17; retain framework per project constraint unless future migration to 3.x is explicitly approved. |
| **RISK-09** | **No Git Repository Initialized Yet** | **Low** | Initialize Git and expand `.gitignore` (dashboard `node_modules/`, `dist/`, `.DS_Store`, generated `data/` assets) before Phase 2 commits. |

---

## 14. Unresolved Hardware & Security Decisions Register

The following decisions MUST be resolved and approved before their blocking phases begin:

| ID | Category | Decision Required | Options / Trade-offs | Recommendation | Blocking Phase |
|---|---|---|---|---|---|
| **DEC-HW-01** | Flash & Module | Keep 4 MB `esp32dev` (WROOM-32, no PSRAM) or upgrade production target to 8 MB / 16 MB ESP32 (or ESP32-S3 with PSRAM)? | 4 MB works with tight custom partitions + NimBLE; 8/16 MB + PSRAM eliminates TLS/BLE/Firebase memory risk | Keep `esp32dev` for dev; approve 4 MB custom partition now and confirm target production module SKU | Phase 2 / 6 / 15 |
| **DEC-HW-02** | Partitions | **Resolved (Phase 6 — Option A Approved)**: `partitions/tankview_4mb.csv` (`webui` `448 KiB` + `datafs` `512 KiB` + `nvs` `32 KiB` + `1,472 KiB` OTA slots) and `board_build.filesystem = littlefs` configured in `platformio.ini`. | Isolates `uploadfs` web assets from operational history permanently | Active in Phase 6 | Resolved |
| **DEC-HW-03** | Schematic & GPIOs | Provide actual TankView 2.0 PCB schematic / prototype pinout? | GPIO assignments cannot be finalized safely without knowing relay drivers, strapping pins, and bus layout | Supply schematic/pinout before coding ESP32 HAL concrete pin map | Phase 2 |
| **DEC-HW-04** | Analog Front-End | Confirm whether external ADC (e.g., ADS1115) is on-board for 4–20 mA, 0–10 V, hydrostatic, and AC sensing? | ESP32 internal ADC is noisy/nonlinear and ADC2 is unusable with Wi-Fi | Include ADS1115 (or equivalent isolated ADC) on I2C bus | Phase 2 / 3 |
| **DEC-HW-05** | External RTC & FRAM | Confirm presence and exact ICs for external RTC (e.g., DS3231) and FRAM (e.g., MB85RC256V)? | Offline hourly consumption profiling needs accurate time across power outages; FRAM prevents flash wear | Include DS3231 + battery backup and 256 Kb I2C FRAM | Phase 2 / 6 / 7 |
| **DEC-HW-06** | AC Power Sensing | Confirm AC voltage & current sensing hardware (CT + ZMPT101B vs. integrated energy IC like HLW8032 / ADE7953 / PZEM)? | Integrated isolated energy IC simplifies RMS calibration and improves mains safety | Specify exact AC front-end before Phase 3 driver implementation | Phase 3 |
| **DEC-HW-07** | Primary & Overflow Sensors | Confirm priority sensor lineup for first bench validation (e.g., JSN-SR04T ultrasonic, 4–20 mA hydrostatic, mechanical float)? | Determines Phase 3 driver implementation priority and bench test fixture | Prioritize 4–20 mA hydrostatic + ultrasonic + float/overflow + flow meter | Phase 3 |
| **DEC-HW-08** | Physical UI & Recovery | **Partially Resolved (Phase 2)**: Surenoo 128×64 ST7567 I2C LCD (`GPIO21`/`22` @ 100 kHz) and `SW1`/`SW2` (`GPIO26`/`27`) confirmed. Still pending: buzzer/LED/LoRa population and final button role bindings. | Structured `ButtonEvent`s implemented with no permanent Phase 2 bindings | Confirm buzzer/LED wiring and assign recovery chord/button policy before Phase 10 | Phase 10 |
| **DEC-HW-09** | Surenoo ST7567 Bench Check | Verify physical module 7-bit I2C address (`0x3F`/`0x3E`/`0x3D`/`0x3C`), supply voltage & 3.3 V SDA/SCL logic compatibility, exact ST7567 U8g2 init profile (`0..3`), contrast, rotation, and 100 kHz transfer duration. | Configurable in `include/board_config.h` (`LCD_I2C_ADDRESS`, `LCD_ST7567_PROFILE`, `LCD_ROTATION_DEG`, `LCD_DEFAULT_CONTRAST`) | Run I2C scanner + voltage measurement + visual bench test before locking defaults | Phase 18 (or earliest bench access) |
| **DEC-SEC-01** | HTTPS Trust Model | Approve Local Sightek Root CA + per-device certificate workflow vs. self-signed TOFU for LAN HTTPS? | Local CA eliminates browser warnings after one-time install; self-signed requires browser exception | Use Sightek Local CA with downloadable `.crt` + TOFU fingerprint fallback for AP onboarding | Phase 9 / 10 / 17 |
| **DEC-SEC-02** | Initial Admin Secret | How should unique per-device initial admin credentials be provisioned (factory NVS image + printed QR/label vs. first-boot serial/OLED)? | Must avoid hardcoded shared defaults while remaining field-serviceable | Factory-generated unique random password flashed to NVS + printed on device enclosure label | Phase 10 |
| **DEC-SEC-03** | PBKDF2 Iteration Target | Approve PBKDF2-HMAC-SHA256 iteration count (e.g., `15,000` iterations ≈ 150–250 ms on ESP32 @ 240 MHz)? | Balances brute-force resistance with acceptable login latency on 240 MHz MCU | Benchmark exact timing on target ESP32 in Phase 10 and lock between 10,000–25,000 iterations | Phase 10 |
| **DEC-SEC-04** | Fallback Mode Policy | **Resolved (Phase 7 Approved)**: Physical predictive/sensorless pumping remains strictly `DISABLED` in production (`predictiveActivationAllowed = false`, `GPIO25` locked OFF); readiness requires `>= 5` valid cycles, `>= 70%` readiness score, `<= 25%` normalized MAE, `<= 20%` level band, and `<= 0.80 × expectedFillDuration` cap; predictive pumping permitted only in isolated mock simulations. | Prevents blind pumping without verified independent overflow & dry-run hardware | Active in Phase 7 | Resolved |
| **DEC-DEV-01** | Host Testing Env | **Resolved (Phase 2)**: `[env:native]` with Unity added to `platformio.ini`; `8/8` Phase 2 HAL & Display unit tests passing. | Keeps `[env:esp32dev]` board/framework/partitions untouched | Maintain host-testable domain logic in every subsequent phase | Resolved |
