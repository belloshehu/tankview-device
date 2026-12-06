# TankView 2.0 — Production Build Environments

## 1. PlatformIO Environments (`platformio.ini`)

All ESP32 environments share the verified hardware baseline (`board = esp32dev`, `framework = arduino`, `partitions/tankview_4mb.csv`, `littlefs`, preserved TankView V2 GPIOs and ST7567 contrast `200U`):

| Environment | Channel | Key Flags | Intended Use |
|---|---|---|---|
| `esp32dev` | `dev` | `TANKVIEW_LOG_LEVEL=4`, `ENABLE_BLE=1`, `ENABLE_OTA=1` | Daily local firmware development & bench testing |
| `esp32dev_hwtest` | `hwtest` | Extends `esp32dev` + `-DTANKVIEW_HWTEST_DIAG=1` | Preliminary & Phase 18 hardware benchmarking (`10 s [BENCH]` output) |
| `esp32dev_staging` | `staging` | `TANKVIEW_STAGING_BUILD=1`, `TANKVIEW_LOG_LEVEL=3`, `CORE_DEBUG_LEVEL=2` | Pre-release soak and QA validation |
| `esp32dev_prod` | `prod` | `-Os`, `TANKVIEW_PROD_BUILD=1`, `TANKVIEW_LOG_LEVEL=2`, `CORE_DEBUG_LEVEL=1` | Commercial production firmware |
| `native` | host | `-DTANKVIEW_NATIVE_TEST`, Unity test framework | Host-based unit and security logic testing |

## 2. Production Exclusions vs. Preserved Safeguards
- **Excluded in `esp32dev_prod`**:
  - 2-second `SensorSerialDiagnostics` serial spam (`displayUiTaskStep`)
  - `[TASKS_3S]` post-boot stack dumps & 30-second periodic `[WIFI_DIAG]` chatter
  - `[BENCH]` hardware-test telemetry (`TANKVIEW_HWTEST_DIAG` unset)
  - Development ECDSA public OTA key (`kDevOtaVerifyPublicKeyPem` excluded — requires external gitignored `include/ota_keys_prod.h`, failing closed if absent)
  - Non-`prod` release channels rejected by `FirmwareManifestValidator`
  - Dashboard dev mocks (`VITE_MOCK_MODE=false` + `stripDevMocksPlugin` verified by `build_dashboard.mjs`)
- **Preserved in ALL environments**:
  - Fail-safe `GPIO25` pump relay OFF default, `SafetyManager`, `PumpController`, `FaultManager`, Core 1 hardware Task Watchdog, RBAC/CSRF/Origin enforcement, `ProductionLogger` (`WARN`/`ERROR` safety/OTA/auth/recovery events), and `St7567U8g2Display` contrast (`200U`).

## 3. Reproducible Build Metadata (`scripts/inject_build_meta.py`)
- Injects sanitized `TANKVIEW_GIT_COMMIT_STR` (8-char short SHA) and deterministic `TANKVIEW_BUILD_ID_STR` (`TANKVIEW_BUILD_ID` env override, or Git `HEAD` commit timestamp `YYYYMMDDHHMM` so SCons object caches stay valid across builds).
- Never embeds host usernames, absolute filesystem paths, private keys, or credentials.

## 4. Measured Phase 17 Build Footprints (`[COMPILE-TIME]`)

| Environment | Static DRAM | ELF Flash | `firmware.bin` | Remaining in `1,664 KiB` `app0` |
|---|---:|---:|---:|---:|
| `esp32dev` | `123,896 B` (`37.8%`) | `1,621,321 B` (`95.2%`) | `1,627,904 B` (`95.54%`) | `76,032 B` (`74.25 KiB`) |
| `esp32dev_prod` | `123,888 B` (`37.8%`) | `1,619,505 B` (`95.0%`) | `1,626,080 B` (`95.43%`) | `77,856 B` (`76.03 KiB`) |
