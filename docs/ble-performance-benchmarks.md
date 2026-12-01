# TankView 2.0 — BLE Performance & Physical Bench Procedure (Phase 15)

## 1. Compile-Time & Host Benchmark Results (`[MEASURED]`)

- **NimBLE Flash Footprint (`h2zero/NimBLE-Arduino @ 1.4.3`, optimized flags)**: **`+265,792 B` (`+259.56 KiB`)** total including full 5-service GATT server, LESC MITM security, compact binary protocol, fragmentation, adapters, GLCD Bluetooth menu, and REST diagnostics.
- **Static DRAM Footprint**: **`+20,380 B` (`+19.90 KiB`)** total (`103,620 B -> 124,000 B`, `37.84%` of `320 KiB`).
- **Flag Savings Realized**: Disabling Central (`-7 KiB`), Observer (`-26 KiB`), NimBLE host logs (`CONFIG_BT_NIMBLE_LOG_LEVEL=5`, `-32 KiB`), and C++ wrapper logs (`CONFIG_NIMBLE_CPP_LOG_LEVEL=0`, `-32 KiB`) saved **`~97 KiB` of Flash** compared to stock defaults.
- **Host Native Stress Benchmark**: `20`-cycle rapid connect/MTU-185/tick/disconnect loop + `PRESSURE_CRITICAL` suspension + hysteresis recovery completed in `12.06 s` with `0` leaked sessions or dropped state invariants (`test_ble_integration_and_stress`).

## 2. Physical Hardware Bench Procedure (`[PENDING PHYSICAL HARDWARE — PHASE 18]`)

No physical flashing was executed during Phase 15. Once flashing is explicitly approved on the physical TankView V2 PCB (`GPIO25` relay isolated OFF), capture `[RES]` Serial output and `GET /api/v1/system/resources` across all 13 benchmark stages:

1. `ENABLE_BLE=0` baseline (`freeHeap`, `minFreeHeap`, `largestFreeBlock`, Core 1 `maxLoopDurationUs`).
2. `BLE initialized` (`esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT)` active).
3. `BLE advertising` (`200–400 ms` interval, `TankView-<HEX>`).
4. `Client connected` (Android + iOS `react-native-ble-plx`).
5. `Service discovery` & `ATT MTU negotiation` (`23 B` vs `247 B`).
6. `GLCD physical pairing window` + `LESC MITM 6-digit passkey` + `NVS bond persistence`.
7. `Application RBAC login` (`PBKDF2` on Core 0 `AuthWorker`).
8. `Live telemetry notifications` (`1 Hz`) & `safety/command indications`.
9. `Bounded historical cursor transfer` (`24` records).
10. `Client disconnection` & `20-cycle reconnect soak`.
11. `Simultaneous Wi-Fi STA + HTTPS/WS + BLE coexistence` (`minFreeHeap`, `largestFreeBlock`, `uxTaskGetStackHighWaterMark`, Core 1 jitter).
12. `Runtime NimBLEDevice::deinit(true)` actual heap recovery check (verify exact bytes returned vs retained by BT controller).
