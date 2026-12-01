# TankView 2.0 — Phase 15 BLE Integration Readiness Assessment

## 1. Current `app0` Flash Gap Analysis

| Metric | Value | Evidence |
|---|---:|---|
| Current `app0` Capacity (`partitions/tankview_4mb.csv`) | `1,507,328 B` (`1,472.00 KiB`) | `[MEASURED — CSV]` |
| Phase 14 Optimized `firmware.bin` | `1,300,160 B` (`1,269.69 KiB`) | `[MEASURED — BIN]` |
| Remaining `app0` Flash Headroom | **`207,168 B` (`202.31 KiB`)** | `[MEASURED — BIN]` |
| NimBLE BLE + GATT Server Footprint | `250–380 KiB` Flash / `40–65 KiB` peak DRAM | `[ESTIMATED]` |
| Estimated Flash Shortfall (unmodified `tankview_4mb.csv`) | **`~48–178 KiB`** | `[ESTIMATED]` |

## 2. Recommended Phase 15 Architectural Path (Zero Hardware Change)

1. **Use NimBLE (never Bluedroid)**: Bluedroid consumes `~500+ KiB` Flash and `~100+ KiB` DRAM, which is infeasible on a 4 MiB / 0 B PSRAM ESP32. NimBLE (`ENABLE_BLE=1`) is mandatory.
2. **Resolve the Flash Gap Before Writing BLE Code** via user-approved choice:
   - **Path A (Partition Rebalancing on Same 4 MiB Chip)**: `webui` uses only `90.80 KiB` of `448 KiB` (`~357 KiB` idle). Rebalancing `webui` to `192 KiB` and `datafs` to `384 KiB` yields **`+192 KiB` for BOTH `app0` and `app1`** (`1,664 KiB` per OTA slot, `~394 KiB` free in `app0`) — fitting NimBLE + Phases 16–19 while preserving dual-slot OTA!
   - **Path B (Compile-Time Feature Profiles)**: Keep `partitions/tankview_4mb.csv` unchanged and disable optional web/export features (`ENABLE_HISTORICAL_EXPORT=0`, etc.) in a dedicated `MOBILE_BLE` build profile.
3. **Coexistence RAM Discipline**: Run BLE in dedicated commissioning / `MOBILE` operating profile or release BT controller memory (`esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT)`) on boot to protect internal DRAM during Wi-Fi/TLS operations.
4. **Control Authority**: All BLE GATT pump/config writes MUST route through `CommandGateway -> PumpController -> SafetyManager`, reusing RBAC/PIN authorization and never bypassing safety interlocks.
