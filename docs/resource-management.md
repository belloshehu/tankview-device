# TankView 2.0 — Runtime Resource Management Architecture (Phase 14)

## 1. Overview

`ResourceManager` (`lib/ResourceManagement/ResourceManager.h/.cpp`) is a zero-heap, deterministic runtime supervisor embedded in the existing Core 0 network/telemetry loop (`src/main.cpp`). It continuously samples real hardware metrics from `Esp32SystemHealthProvider` (`lib/SystemHealth/`) and coordinates admission control across non-critical services.

```mermaid
flowchart LR
    PROV["Esp32SystemHealthProvider<br/>(Free Heap, Min Heap, Largest Block,<br/>Flash, PSRAM=0, Chip/CPU Info)"] --> RM["ResourceManager<br/>(Zero-Heap Hysteresis Evaluator)"]
    STOR["StorageManager<br/>(datafs Utilization %)"] --> RM
    WS_CNT["WebSocketManager<br/>(Active Client Count)"] --> RM

    RM -->|"allowHistoricalExport()"| EXP["Export Endpoints<br/>(HTTP 503 RESOURCE_RESTRICTED)"]
    RM -->|"getEffectiveHistoryPageLimit()"| HIST["History Endpoints<br/>(Bounded Page Clamping)"]
    RM -->|"allowNewWebSocketClient()"| WSG["WebSocket Admission<br/>(Cap Under Pressure)"]
    RM -->|"getTelemetryIntervalMultiplier()"| TELE["Telemetry Broadcast Cadence<br/>(1x / 2x / 4x)"]
    RM -->|"allowBackgroundTraining()"| PRED["PredictionEngine Training<br/>(Deferred Under High Pressure)"]
    RM -->|"GET /api/v1/system/resources"| API["Diagnostics UI &<br/>Serial [RES] Summary"]
```

## 2. Extended Hardware & Heap Telemetry (`Esp32SystemHealthProvider`)

On ESP32 hardware (`#ifdef ARDUINO`), `Esp32SystemHealthProvider` directly queries ESP-IDF / Arduino-ESP32 runtime APIs:
- `esp_get_free_heap_size()` & `esp_get_minimum_free_heap_size()`
- `heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)`
- `heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)` — critical for detecting fragmentation before TLS handshakes fail
- `ESP.getHeapSize()`, `ESP.getPsramSize()` (`0 B` confirmed), `ESP.getFreePsram()` (`0 B` confirmed)
- `ESP.getFlashChipSize()` (`4,194,304 B` confirmed), `ESP.getSketchSize()`, `ESP.getFreeSketchSpace()`
- `ESP.getChipModel()`, `ESP.getChipRevision()`, `ESP.getChipCores()`, `ESP.getCpuFreqMHz()`

In native unit-test builds, deterministic mock providers inject exact heap, fragmentation, and storage pressure waves to verify hysteresis and admission control.

## 3. Fragmentation Ratio Calculation

$$\text{fragmentationPct} = \left(1 - \frac{\text{largestFreeBlockBytes}}{\text{freeHeapBytes}}\right) \times 100$$

High fragmentation with adequate total free heap still triggers pressure escalation because TLS (`mbedtls`) and HTTP response framing require contiguous DRAM blocks.
