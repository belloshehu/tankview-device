# TankView 2.0 — Phase 18 Production Firmware Optimization Report

**Organization**: Sightek Nigeria Limited  
**Branch**: `phase18-prod-opt` (branched from `ota` @ `827cdf4`; preserves `main` @ `a5e76b0` and `ota` untouched)  
**Firmware Version**: `2.0.0-p18`  
**Target Hardware**: Fabricated TankView V2 PCB + ESP32-WROOM-32 (`ESP32-D0WD-V3 rev 3.1`, `4 MiB` Flash, `0 B` PSRAM)

---

## 1. Optimization Principles Enforced
- **Zero Safety Weakening**: Fail-safe `GPIO25` relay OFF lock, `PumpController` FSM, `SafetyManager` interlocks, Core 1 hardware TWDT, fault latching, and max-runtime enforcement remain 100% intact across every build profile.
- **Zero Security Weakening**: Salted PBKDF2-HMAC-SHA256 (`50,000` iter), default-deny RBAC, CSRF/Origin validation, fail-closed per-device HTTPS TLS 1.2, HSTS, rate limiting, physical GLCD authorization, secret-redacting `ProductionLogger`, and ECDSA P-256 + SHA-256 dual-slot OTA verification remain 100% intact.
- **Zero Hardware / Partition Changes**: `board = esp32dev`, `framework = arduino`, `partitions/tankview_4mb.csv`, `littlefs`, `include/board_config.h` GPIOs, and ST7567 contrast (`200U` + U8g2 default regulator ratio) preserved verbatim.
- **True Compile-Time Exclusion**: Stripped features compile to **`0 B`** via `#if` guards, `lib_ignore`, `-ffunction-sections -fdata-sections -Wl,--gc-sections`, and Vite tree-shaking (never merely hidden in UI).

## 2. Implemented Optimizations & Measured Impact

| Optimization Area | Implementation | Measured Impact (`[COMPILE-TIME]` / `[PHYSICAL]`) |
|---|---|---|
| **Production Wi-Fi Profile (`ENABLE_BLE=0`)** | `esp32dev_prod_wifi` omits `NimBLE-Arduino`, `lib/Ble`, `libbtdm_app`, and `gBleManager` | **`-289,824 B` (`-17.82%`)** `.bin` (`1,336,256 B` = `78.42%` of `app0`, `359.06 KiB` free); **`-27,636 B` (`-22.31%`)** static DRAM (`96,252 B` = `29.37%`) |
| **True Extended-Diagnostics Stripping** | `#if ENABLE_EXTENDED_DIAGNOSTICS` across `DiagnosticBaseline`, `MaintenanceScheduler`, `PredictiveMaintenanceEngine`, `ApiDiagnosticsRoutes`, `BleAdapters`, `BleManager`, `MenuManager`, `main.cpp` | `DiagnosticBaseline` `0 B`, `MaintenanceScheduler` `0 B`, `PredictiveMaintenanceEngine` `0 B`, `ApiDiagnosticsRoutes` `13,723 -> 272 B`, `-2,728 B` `.bss` (`gMaintenanceEngine`) |
| **Analytics & Bulk Export Stripping** | `#if ENABLE_HISTORICAL_ANALYTICS` / `#if ENABLE_HISTORICAL_EXPORT` across `EnergyEstimator`, `ApiDataRoutes`, `ApiRouter` (`501 FEATURE_DISABLED_IN_PROFILE`) | `ApiDataRoutes` `23,224 -> 17,745 B` (`-5,479 B`), `EnergyEstimator` `0 B` |
| **Dev Demos, Mocks & Serial Spam Stripping** | `#if ENABLE_DEV_SIMULATION` / `#if !TANKVIEW_PROD_BUILD` across `Phase2DemoScreen`, `Phase3SensorDemoScreen`, `SensorSimulation`, `SensorSerialDiagnostics`, `lib_ignore = Simulation` | `Phase2DemoScreen` `0 B`, `Phase3SensorDemoScreen` `0 B`, `SensorSimulation` `0 B`, `SensorSerialDiagnostics` `0 B` (`-7.4 KiB` Flash) |
| **Production Static Buffer Sizing** | `#if TANKVIEW_PROD_BUILD` bounds in `app_config.h`: `AUTH_MAX_USERS=2`, `AUTH_MAX_SESSIONS=3`, `AUTH_AUDIT_CAPACITY=16`, `WS_MAX_CLIENTS=2`, `WS_MAX_SUBS_PER_CLIENT=8`, `WS_OUTBOUND_QUEUE_PER_CLIENT=2`, `CMD_RESULT_RETENTION_CAPACITY=8`, `STORAGE_WRITE_QUEUE_CAPACITY=8` | **`-12,920 B` (`-10.43%`)** static DRAM even in BLE-enabled `esp32dev_prod_connected` (`123,888 -> 110,968 B`) |
| **Core 0 Task Consolidation (`6 → 5` Tasks)** | Merged 1 Hz `predictionTaskStep()` into 250 ms Core 0 `storageTaskStep()` (`TaskManager` skips null optional tasks) | Eliminated 1 FreeRTOS task + TCB + `3,584 B` stack DRAM; Core 1 `ControlSafety` & Core 0 `AuthWorker` remain strictly isolated |
| **HTTPS TLS 1.2 Runtime Heap Fixes (`HW-DEF-04` & `HW-DEF-05`)** | Pre-warmed `ESP.getSketchSize()` (`0` `bootloader_mmap` errors); boot-profile `esp_bt_controller_mem_release(ESP_BT_MODE_BTDM)` in `LOCAL_WEB`; exact-sized TLS PEM buffers; transient per-request HTTP scratch; `TLS_MAX_CONCURRENT_SOCKETS=1` + LRU purge | **Physically verified on `TV-035DEC`**: idle HTTPS heap `22,004 -> 60,296 B`, 7/7 live TLS 1.2 requests `200`/`401`/`503` PASS (`15,500 B` active TLS, `7,188 B` min heap, `59,992 B` post-close, `0` leaks) |
| **Lightweight `PROD_LITE` Embedded Dashboard** | Vite `stripProdLitePlugin` tree-shakes `AnalyticsPage`, `PredictionsDiagnosticsPage`, and `MaintenancePage` out of `data/www/` while retaining all monitoring, pump control, calibration, Wi-Fi, settings & OTA screens | Staged `webui` dropped `106.84 -> 91.01 KiB` (**`-14.8%`**, `47.4%` of `192 KiB`), `0` CDNs, `0` mock leaks, `14/14` Vitest (`59/59` tests) PASS |
