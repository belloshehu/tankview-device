# TankView 2.0 — Complete System Integration Architecture (Phase 14)

## 1. Confirmed Hardware Platform

All subsystem integration operates strictly within the physically confirmed ESP32 constraints documented in `AGENTS.md` and `docs/hardware-specification.md`:

| Parameter | Confirmed Value | Evidence Class |
|---|---|---|
| Physical Flash | `4,194,304 B` (`4 MiB`) | Physically confirmed on target ESP32 |
| PSRAM Capacity / Free PSRAM | `0 B` / `0 B` | Physically confirmed on target ESP32 |
| Usable Static DRAM | `327,680 B` (`320 KiB`) | ESP32 hardware architecture |
| Diagnostic-Sketch Free Heap | `333,804 B` (~`326 KiB`) | Reference only — **not** full-firmware runtime heap |
| Approved Partition Table | `partitions/tankview_4mb.csv` (`app0` 1,472 KiB, `app1` 1,472 KiB, `webui` 448 KiB, `datafs` 512 KiB, `nvs` 32 KiB, `otadata` 8 KiB, `coredump` 64 KiB) | Unchanged |
| GPIO & PCB Compatibility | `include/board_config.h` (`GPIO25` physical relay locked OFF) | Preserved |

## 2. Integrated Dual-Core System Architecture

`ApplicationCoordinator` and `ResourceManager` (`lib/ResourceManagement/`) are embedded directly inside the existing 6-task dual-core FreeRTOS architecture with **zero additional FreeRTOS tasks** (`DEC-P14-03`).

```mermaid
flowchart TB
    subgraph Core1["Core 1 — Deterministic Real-Time Control (Isolated from Network & Flash I/O)"]
        SM["SensorManager<br/>(Float / Reed / HX710B)"]
        SAFE["SafetyManager<br/>(Independent Interlocks — Non-Bypassable)"]
        PUMP["PumpController<br/>(Deterministic FSM, GPIO25 Fail-Safe OFF)"]
        UI["GLCD + Button Input Task"]
        SM --> SAFE
        SAFE --> PUMP
        PUMP --> UI
    end

    subgraph IPC["Lock-Free / Bounded Inter-Core Bridges"]
        SNAP["TelemetrySnapshot Bus"]
        CMDQ["CommandGateway Queue<br/>(Authorized, Priority-Ranked)"]
        RES["ResourceManager + ApplicationCoordinator<br/>(Zero-Heap Health, Readiness & Admission Control)"]
    end

    subgraph Core0["Core 0 — Connectivity, Persistence, Prediction & Diagnostics"]
        WIFI["WiFiManager (STA/AP + mDNS)"]
        HTTP["WebServer + ApiRouter<br/>(30 REST Routes + Gzip LittleFS WebUI)"]
        WS["WebSocketManager<br/>(Bounded 4-Slot/Client Outbound Queue)"]
        AUTH["Authentication + Authorization + CSRF + Audit"]
        STOR["StorageManager<br/>(NVS + LittleFS datafs, 12-Slot Async Queue)"]
        PRED["PredictionEngine + ModelPersistence<br/>(Advisory Only — Never Overrides Safety)"]
        WIFI --> HTTP
        WIFI --> WS
        HTTP --> AUTH
        WS --> AUTH
        AUTH --> CMDQ
        STOR --> PRED
    end

    Core1 --> SNAP
    SNAP --> Core0
    CMDQ --> PUMP
    RES -.->|"Admission Control (503 / Throttle)"| HTTP
    RES -.->|"Training Gate"| PRED
    RES -.->|"Never Weakens Safety"| SAFE
```

## 3. Control & Safety Authority Invariants

1. **Single Pump Authority**: Every pump command (automatic, REST, WebSocket, physical button, future BLE/cloud) routes through `CommandGateway -> PumpController` and is vetted by `SafetyManager`.
2. **Non-Bypassable Safety**: `ResourceManager` pressure throttling (`PRESSURE_ELEVATED`, `PRESSURE_HIGH`, `PRESSURE_CRITICAL`) restricts non-critical services (exports, WebSocket cadence, history page size, background model training) and **never** weakens or bypasses `SafetyManager` interlocks or Core 1 pump control.
3. **Read-Only Predictive Advisory**: `PredictionEngine` remains strictly advisory (`physicalPredictivePumpingEnabled = false`).
4. **Offline Autonomy**: All 30 REST endpoints, WebSocket telemetry, authentication, calibration, analytics, and gzipped dashboard assets run 100% locally with zero internet or CDN dependencies.
