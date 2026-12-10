# TankView 2.0 — ESP32 Multicore Architecture (Phase 10 Updated)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 10 Implemented (6-Task Dual-Core Compile & Host IPC Verified — On-Target Dual-Core RF, TLS & PBKDF2 Timing Pending Phase 18)  
**Primary Implementation**: `lib/TaskManagement/TaskConfiguration.h`, `TaskManager.h/.cpp`, `InterCoreCommunication.h/.cpp`, `src/main.cpp`

---

## 1. Framework & System Task Inspection (Arduino-ESP32 `2.0.17` / ESP-IDF `4.4.7`)

- **Core 0 (PRO_CPU)**: Hosts `IDLE0` (prio `0`, TWDT), `ipc0`, `esp_timer` (prio `22`), ESP-IDF `wifi` (prio `23`), lwIP `tiT` (prio `18`), `sys_evt` (prio `20`), `esp_http_server`/`esp_https_server` (pinned to Core `0`), and TankView's **5 Core 0 application tasks** (`Prediction`, `Storage`, `Network`, `DisplayUI`, and Phase 10 `AuthWorker`).
- **Core 1 (APP_CPU)**: Hosts `IDLE1` (prio `0`, TWDT), `ipc1`, idle Arduino `loopTask` (sleeping at `1,000 ms`), and TankView's exclusive real-time **`ControlSafetyTask`** (prio `4`, `25 ms`, TWDT subscribed).
- **System Affinities Preserved**: TankView never alters ESP-IDF system task affinities or priorities, and keeps all Core 0 application priorities (`1–2`) strictly below system/Wi-Fi tasks while yielding on every iteration so `IDLE0` and `IDLE1` are never starved.

---

## 2. ESP32 6-Task Multicore Architecture (Phases 9 & 10 WebServer + AuthWorker Integration)

```mermaid
flowchart TB
    subgraph CPU1["ESP32 Core 1 (APP_CPU) — Exclusive Deterministic Control & Safety"]
        C1["ControlSafetyTask\nPrio 4 | Stack 4096 B | 25 ms (vTaskDelayUntil)\nHardware TWDT Subscribed\n- Physical Buttons (incl. SW1+SW2 Priority Stop)\n- SensorManager, SafetyManager & PumpController (GPIO25 Locked OFF)\n- Non-blocking CommandGateway Drain (timeout 0)\n- IndicatorController & SystemHealthMonitor"]
        I1["IDLE1 (Prio 0, System TWDT)"]
    end

    subgraph CPU0["ESP32 Core 0 (PRO_CPU) — Networking, Web/WS, Auth, Intelligence, Storage & UI"]
        N0["NetworkTask\nPrio 2 | Stack 4096 B | 100 ms + Notify\n- WiFiManager, ProvisioningManager, CaptivePortal\n- MdnsService, NtpSyncManager\n- WebServerManager (/api/v1, /ws/v1, webui Static)\n- CommandGateway Expiry & Session Revalidation"]
        A0["AuthWorker (Phase 10)\nPrio 1 | Stack 4096 B | 200 ms + Notify\n- Single-Concurrency Serialized PBKDF2-HMAC-SHA256 Queue (depth 4)\n- Session Expiry & Physical Auth Housekeeping"]
        P0["PredictionTask\nPrio 2 | Stack 4096 B | 1000 ms + Notify\n- Incremental Paginated Learning & Estimators"]
        S0["StorageTask\nPrio 2 | Stack 4096 B | 250 ms + Notify\n- Exclusive Operational NVS & LittleFS (datafs) Owner"]
        D0["DisplayUiTask\nPrio 1 | Stack 4096 B | 200 ms (<= 5 FPS)\n- Exclusive ST7567 I2C Bus Owner & Security/Physical Auth Screens"]
        SYS0["ESP-IDF System Tasks (wifi, tiT, sys_evt, esp_http/https_server, IDLE0)"]
    end

    C1 <-->|"InterCoreHub + CommandGateway"| N0 & P0 & S0 & D0
    N0 <-->|"Auth Queue / Session Validation"| A0
    D0 <-->|"PhysicalAuthorizationService (GLCD)"| A0
    C1 -. "ZERO Auth/PBKDF2/TLS/Network Blocking" .- A0
```

---

## 3. Core Isolation & Emergency Shutdown Invariant

- **Core 1 Exclusivity**: Adding `NetworkTask` on Core 0 keeps **Core 1** 100% dedicated to `ControlSafetyTask`. Wi-Fi scans, SoftAP client handshakes, DNS queries, HTTP portal requests, mDNS probes, and NTP syncs execute solely on Core 0 alongside ESP-IDF's `wifi` and `tiT` tasks.
- **Zero Locks on Emergency Path**: Core 1 emergency shutdown (`SafetyManager` -> `Esp32Relay::forceOff()`) touches zero `InterCoreHub` mutexes, zero network queues, zero flash I/O, and zero I2C transactions.
- **Non-Blocking Event Handler**: `Esp32WiFiDriver`'s `WiFi.onEvent` callback performs zero heavy work — it simply enqueues a tiny fixed-size `WiFiDriverEvent` and wakes `NetworkTask`.

---

## 4. Honest ESP32 Dual-Core SPI Flash-Cache Limitation

> [!WARNING]
> **SPI Flash Writes Briefly Stall Both Cores**:
> On ESP32, writing to internal SPI flash (operational NVS/LittleFS on `StorageTask`, or committing verified Wi-Fi credentials to `tv_net` NVS on `NetworkTask`) temporarily disables SPI flash cache on **both** cores for several milliseconds. TankView mitigates this by writing `tv_net` **only** on explicit configuration changes (verify-before-commit), batching operational LittleFS writes (`30 s`), keeping emergency shutdown 100% flash-free, and keeping `GPIO25` physically locked OFF until Phase 18 physical oscilloscope/logic-analyzer shutdown-latency verification under live Wi-Fi + flash load.


---

## Phase 11 Addendum — Embedded Web Dashboard Serving & Core Isolation

- **Core 0 Static Gzipped Asset Serving**: `Esp32HttpServerTransport::handleStaticRequest` streams pre-compressed assets (`data/www/*.gz`, total `44.05 KiB` across `9.83%` of the isolated `448 KiB` `webui` LittleFS partition) in `1 KiB` chunks on **Core 0** with `Content-Encoding: gzip`, `X-Content-Type-Options: nosniff`, and strict `Content-Security-Policy` + `X-Frame-Options: DENY` + `Referrer-Policy: no-referrer` on `text/html` (`DEC-FE-03`).
- **Single WebSocket Per Browser Tab**: `dashboard/src/services/websocketService.ts` maintains at most one shared `/ws/v1` connection per tab with role-filtered topic subscriptions and exponential backoff with jitter (`1s..30s`), staying comfortably within the ESP32 4-client cap.
- **Zero Core 1 Impact**: Dashboard HTTP static serving, REST polling, and WebSocket framing execute strictly on Core 0 and read lock-free `TelemetrySnapshot` copies; Core 1 `SafetyManager`, `SensorManager`, and `PumpController` execution remains isolated and flash-write-free during emergency shutdowns.


---

## Phase 12 Addendum — Browser-Side Animation & Read-Only Telemetry Offloading

- **Zero Graphics / Chart Workload on ESP32**: `AnimatedTank`, `PumpVisualization`, `WaterFlowPipe`, `LiveWaterLevelChart`, and `FloatTransitionTimeline` execute 100% in the browser compositor (`transform`/`opacity` CSS animations + pure SVG), adding zero FreeRTOS tasks and zero Core 1 workload.
- **Unchanged Telemetry Publication Cadence**: Smooth tank water-level transitions (`650 ms` CSS transform) and local 1 Hz runtime display ticks interpolate visually in the browser without increasing ESP32 WebSocket publication rates or competing with Core 1 safety/sensing loops.
- **Additive Read-Only API Enrichment (`DEC-P12-01`)**: Exposing `tank.geometry`, `waterDepthPct`, `waterVolumePct`, `minPossibleLevelPct`, `maxPossibleLevelPct`, `discreteStepId`, `floatControlMode`, and `installationVerified` on Core 0 reads existing immutable Core 1 snapshot/config fields with `+0 B` static DRAM overhead.


---

## Phase 17 Multicore & Flash Write Discipline (2026-12-05)

- **Zero New FreeRTOS Tasks**: `FirmwareUpdateManager`, `BootValidationManager`, `FirmwareRecoveryManager`, `ConfigurationMigrationManager`, `FactoryResetManager`, and `ProductionLogger` execute strictly inside existing Core 0 `NetworkTask` and `esp_http_server` (`httpd`) callbacks.
- **Core 1 Isolation Preserved**: `ControlSafety` remains exclusively pinned to Core 1 (Priority 4, TWDT-subscribed) with `PumpController` held in `CONFIGURATION_PENDING` / `maintenanceInhibited_` (`GPIO25` OFF) before any OTA flash erase or write starts.
- **Dual-Core SPI Flash Cache Consideration**: ESP32 SPI flash writes briefly pause flash cache across both cores. `Esp32OtaPartitionAdapter` uses `OTA_WITH_SEQUENTIAL_WRITES` (progressive per-sector erase rather than a single multi-second full-partition erase), and `Esp32HttpServerTransport::handleFirmwareUploadRequest()` streams `2,048 B` chunks with cooperative `vTaskDelay(1)` yields every 4 chunks while BLE and WebSockets are paused by `UpdateSafetyPolicy`.
- **Corrected Stack Inventory**: `5 × 4,096 B` + `6,144 B` (`NetworkTask`) + `6,144 B` (`httpd`) = **`32,768 B` (`32.00 KiB`)** total app + HTTP task stacks.
