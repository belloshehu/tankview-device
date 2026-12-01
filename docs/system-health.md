# TankView 2.0 — System Health Monitoring & Watchdog Supervision

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 5 Implemented (Compile + Native Unity Verified — Hardware Bench Pending)

---

## 1. Monitored Health Metrics (`SystemHealthMonitor`)

Implemented in `lib/SystemHealth/` ([SystemHealthMonitor.h](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/lib/SystemHealth/SystemHealthMonitor.h), [Esp32SystemHealthProvider.cpp](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/lib/SystemHealth/Esp32SystemHealthProvider.cpp)) with low-overhead deterministic sampling:

| Metric | Source (ESP32) | Default Threshold / Policy | Safety Escalation |
|---|---|---|---|
| **Reset Reason** | `esp_reset_reason()` | `BROWNOUT` / `UNKNOWN` -> `UNEXPECTED_RESET`; `TASK_WDT` / `INT_WDT` / `OTHER_WDT` / `PANIC` -> `WATCHDOG_RESET` | `BROWNOUT`: `WARNING` + `60 s` startup cooldown; `WDT`/`PANIC`: `CRITICAL` + `LOCKOUT` |
| **Control-Loop Duration** | `IClock::micros()` (`beginLoop()`/`endLoop()`) | `maxLoopBudgetUs = 50,000 us` (`50 ms`), `maxConsecutiveMissedDeadlines = 5` | Stops feeding watchdog + raises `LOOP_DEADLINE_EXCEEDED` (`CRITICAL` lockout) |
| **Free / Min Heap** | `ESP.getFreeHeap()`, `ESP.getMinFreeHeap()` | Warning `<= 48 KiB`, Critical `<= 24 KiB` | `LOW_HEAP_WARNING` (`WARNING`) / `LOW_HEAP_CRITICAL` (`CRITICAL` lockout) |
| **Hardware Watchdog** | `Esp32Watchdog` (`esp_task_wdt`, `5 s`) | Fed ONLY when `!loopDeadlineFault && taskHealthOk` | Hardware reset forces `GPIO25` safe OFF |
| **Queue Overflows** | `SafetyEventLog::overflowCount()` & `reportEventQueueOverflow()` | Any overflow `> 0` | `EVENT_QUEUE_OVERFLOW` (`WARNING`) |
| **Config & Storage Integrity** | `SensorConfigurationService` + `NvsConfigurationStorage` | CRC32 / schema mismatch or NVS save failure | `CONFIG_CORRUPTED` (`CRITICAL` lockout) / `STORAGE_FAILURE` (`ERROR`) |
| **Interrupted Session Hook** | `InterruptedSessionNotice` | Prepared interface for Phase 6 NVS/datafs persistence | Never auto-resumes an interrupted pumping session |

---

## 2. Power Interruption & Brownout Behavior

1. **Immediate Fail-Safe Boot OFF**: `gPumpRelay.initSafeOff()` and `gPumpRelay.forceOff()` execute at line 1 of `setup()` before any serial, I2C, sensor, or NVS initialization.
2. **No Auto-Resume**: TankView **never** resumes a pumping cycle that was interrupted by power loss, brownout, or watchdog reset.
3. **Reset-Reason Limitations**: `esp_reset_reason()` does **not** measure AC mains voltage quality, brief voltage sags above the ESP32 brownout threshold, or relay contact welding. External hardware surge/undervoltage protection remains mandatory.

---

## 3. Limits of Software-Based Watchdog Protection

> [!WARNING]
> **Watchdog Protection Boundaries**:
> - `esp_task_wdt` (`5 s`) recovers from hung Core 1 loops, deadlocks, or infinite waits, but introduces up to `5 s` of delay before resetting the MCU.
> - A watchdog reset **cannot** cut power if the external pump relay or AC contactor contacts are physically welded closed, or if `GPIO25` lacks an external pull-down resistor during bootloader reset states.
> - Independent hardware overflow and motor overload protection wired directly in the contactor coil circuit remain non-negotiable.
