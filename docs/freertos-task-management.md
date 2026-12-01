# TankView 2.0 — FreeRTOS Task Management Specification (Phase 10 Updated)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 10 Implemented (6-Task Dual-Core FreeRTOS Layout)  
**Primary Implementation**: `lib/TaskManagement/TaskConfiguration.h`, `TaskManager.h/.cpp`, `TaskDiagnostics.h/.cpp`

---

## 1. Final 6-Task FreeRTOS Allocation Table

| Task Name | Core | Priority | Stack Allocation | Period / Trigger | Max Budget | TWDT | Exclusive Resource Ownership |
|---|---:|---:|---:|---|---:|---|---|
| `ControlSafety` | **1** | **4** | `4,096 B` | `25 ms` (`vTaskDelayUntil`) | `50 ms` | **Yes** | `ButtonManager`, `SensorManager`, `SafetyManager`, `PumpController`, `Esp32Relay` (`GPIO25`), `IndicatorController`, `SystemHealthMonitor`, non-blocking `CommandGateway` drain |
| `Prediction` | **0** | **2** | `4,096 B` | `1,000 ms` + `ulTaskNotifyTake` | `250 ms` | No | `PredictionEngine`, 4 statistical models, estimators, evaluator |
| `Storage` | **0** | **2** | `4,096 B` | `250 ms` + `ulTaskNotifyTake` | `150 ms` | No | `StorageManager`, operational NVS (`tv_cfg`/`tv_cal`/`tv_safe`/`tv_stat`), `LittleFsAdapter` (`datafs`), `ModelPersistenceService` |
| `Network` | **0** | **2** | `4,096 B` | `100 ms` + `ulTaskNotifyTake` | `150 ms` | No | `WiFiManager`, `ProvisioningManager`, `CaptivePortal`, `MdnsService`, `NtpSyncManager`, `WebServerManager` (`/api/v1`, `/ws/v1`, `webui`), `CommandGateway` expiry & session revalidation |
| `DisplayUI` | **0** | **1** | `4,096 B` | `200 ms` (`vTaskDelayUntil`, `<= 5 FPS`) | `180 ms` | No | `DisplayManager`, `St7567U8g2Display` (`GPIO21`/`22` I2C), `MenuManager` rendering (incl. Security & Physical Auth), `SensorSerialDiagnostics` |
| `AuthWorker` *(Phase 10)* | **0** | **1** | `4,096 B` | `200 ms` + `ulTaskNotifyTake` | `400 ms` | No | `AuthenticationManager` single-concurrency serialized PBKDF2-HMAC-SHA256 queue (depth `4`), `SessionManager` expiry, `PhysicalAuthorizationService` housekeeping |
| **Total App Stacks** | — | — | **`24,576 B` (`24 KiB`)** | — | — | — | Plus `8 KiB` idle Arduino `loopTask` sleeping at `1,000 ms`, plus `6 KiB` HTTP (`8 KiB` HTTPS) `esp_http_server` Core 0 task when web server active |

---

## 2. Scheduling, Backwards Compatibility & Health Guarantees

1. **No Busy-Wait Loops**: `ControlSafety` and `DisplayUI` pace cleanly with `vTaskDelayUntil()`; `Prediction`, `Storage`, and `Network` block efficiently on `ulTaskNotifyTake(pdTRUE, periodTicks)` with bounded wakeups so `IDLE0` and `IDLE1` always run.
2. **Optional `networkStep` Callback**: `TaskCallbacks` accepts an optional 6th callback (`networkStep = nullptr`), preserving full backwards compatibility with Phase 7 4-task tests while spawning `NetworkTask` whenever `networkStep != nullptr`.
3. **Watchdog Discipline**: Only `ControlSafetyTask` subscribes to the ESP32 Task Watchdog Timer (`5 s`) and calls `gSysHealthMonitor.feedWatchdogIfHealthy()`.
4. **Graceful Task-Init Failure Fallback**: If `InterCoreHub::init()` or any `xTaskCreatePinnedToCore()` call fails, `TaskManager::startTasks()` cleans up partially created tasks, sets `fallbackMode_ = true`, and `loop()` falls back cleanly to single-core sequential stepping while keeping `GPIO25` strictly OFF.
5. **Honest Diagnostics (`MulticoreDiagnosticsSnapshot`)**: Tracks per-task `stackHighWaterFreeBytes` (`uxTaskGetStackHighWaterMark`), `lastExecDurationUs`, `maxExecDurationUs`, `maxPeriodJitterUs`, `missedDeadlines`, `watchdogFeeds`, queue depths/overflows (including `networkCommandOverflows` & `networkEventOverflows`), `minFreeHeapBytes`, and `lastEmergencyShutdownLatencyUs`. `cpuUtilizationSupported` remains explicitly `false` (never fabricated).
