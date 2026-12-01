# TankView 2.0 — Accelerated & Physical Soak Testing (Phase 14)

## 1. Accelerated 24-Hour Simulated Soak Test (`native` Unity)

Verified in `test/test_phase14_integration_and_resources/test_phase14_integration_and_resources.cpp` (`test_accelerated_24h_soak_with_pressure_waves`):

- **Simulated Horizon**: `1,440` simulated minutes (24 hours continuous operation).
- **Workload Profile**: `6` full pump fill/depletion cycles interleaved with `4` transient heap/fragmentation pressure waves (`NORMAL -> ELEVATED -> HIGH -> CRITICAL -> NORMAL`).
- **Assertions Verified**:
  1. `ResourceManager` escalates immediately on every pressure wave and recovers cleanly via 3-sample + `8 KiB` hysteresis with zero stuck pressure states.
  2. `ApplicationCoordinator` transitions smoothly between `READY_LOCAL_WEB` and `DEGRADED_RESOURCE` and returns to `READY_LOCAL_WEB` upon recovery.
  3. Zero safety interlock bypasses; emergency stop and pump lockout invariants hold throughout all 1,440 ticks.
  4. Zero unbounded queue growth or memory leaks (all core queues strictly bounded).

> **Honesty Note**: This accelerated 24-hour soak test validates deterministic logic, state machines, hysteresis, and bounded queues on the host `native` environment. It does **NOT** substitute for a real-time 24-hour physical ESP32 hardware soak test with live Wi-Fi, lwIP sockets, mbedTLS, and LittleFS flash wear.

## 2. Planned Physical 24-Hour Bench Soak Protocol (Phase 18 / Post-Approval)

1. Flash approved firmware & `webui` image to physical TankView V2 PCB (`GPIO25` physical relay isolated/verified OFF).
2. Run 24 hours continuous STA/AP operation with 2–4 active WebSocket clients and periodic REST polling.
3. Capture hourly `/api/v1/system/resources` snapshots (`freeHeapBytes`, `minimumFreeHeapBytes`, `largestFreeBlockBytes`, `fragmentationPct`, `datafsUtilizationPct`, uptime, reset reason, WDT count).
4. Acceptance bar: `0` unexpected resets, `0` WDT triggers, `minimumFreeHeapBytes >= 32 KiB`, `largestFreeBlockBytes >= 16 KiB`, flat heap trend after hour 1.
