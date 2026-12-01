# TankView 2.0 — Memory Optimization & Heap Management (Phase 14)

## 1. Zero-PSRAM Discipline (`0 B` Confirmed)

Because the confirmed TankView PCB ESP32 module has **zero PSRAM (`0 B`)** and **`327,680 B` (`320 KiB`)** total static+dynamic internal DRAM:
1. No PSRAM-dependent libraries or `ps_malloc` allocations are permitted.
2. Core 1 tasks (`SensorManager`, `SafetyManager`, `PumpController`, GLCD/Button UI) execute with **zero dynamic heap allocation** in steady state.
3. All queues, telemetry snapshots, ring buffers, and cryptographic buffers use fixed-size compile-time bounds in `include/app_config.h`.

## 2. Static DRAM Reduction Achieved in Phase 14

- **Before (Phase 13 ELF)**: `118,908 B` (`36.29%` of `320 KiB`)
- **After (Phase 14 ELF)**: **`103,620 B` (`31.62%` of `320 KiB`)**
- **Net Reclaimed**: **`15,288 B` (`14.93 KiB`)** despite adding `ResourceManager`, `ApplicationCoordinator`, extended hardware health metrics, and new diagnostics endpoints.
- **Estimated Pre-Wi-Fi Boot Free DRAM**: `~164,668 B` (`~160.81 KiB`) after subtracting static DRAM (`101.19 KiB`), measured application stacks (`30.00 KiB`), and estimated ESP-IDF framework stacks (`~28 KiB`).

## 3. Heap Fragmentation Defenses

- **Largest Contiguous Block Tracking**: `Esp32SystemHealthProvider` reports `heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)` alongside total free heap and minimum ever free heap.
- **Bounded JSON Serialization**: `ApiRouter` and `TelemetryService` serialize into fixed stack/static `char[]` buffers (`snprintf`) instead of concatenating `Arduino String` objects in loops.
- **Admission Control Before OOM**: `ResourceManager` rejects heavy allocations (CSV/JSON historical exports, extra WebSocket clients, background training) as soon as `largestFreeBlock < 20 KiB` or `freeHeap < 44 KiB`, preserving contiguous DRAM for TLS handshakes and active operator control.
- **Pending Physical Bench Verification**: Real-world runtime minimum free heap, largest block under 4 concurrent WebSocket clients + TLS, and per-task FreeRTOS stack high-water marks (`uxTaskGetStackHighWaterMark`) must be measured on the physical TankView PCB before Phase 15 hardware finalization.
