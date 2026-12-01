# TankView 2.0 — Heap Management Policy (Phase 14)

Companion reference to `docs/memory-optimization.md` and `docs/resource-pressure-policy.md`.

| Metric | Source on ESP32 | Normal Target | Elevated Threshold | High Threshold | Critical Threshold |
|---|---|---:|---:|---:|---:|
| Free Internal Heap | `heap_caps_get_free_size(INTERNAL \| 8BIT)` | `>= 64 KiB` | `< 64 KiB` | `< 44 KiB` | `< 28 KiB` |
| Largest Contiguous Block | `heap_caps_get_largest_free_block(INTERNAL \| 8BIT)` | `>= 32 KiB` | `< 32 KiB` | `< 20 KiB` | `< 12 KiB` |
| Minimum Ever Free Heap | `esp_get_minimum_free_heap_size()` | Tracked monotonically in `/api/v1/system/resources` | — | — | Logged as low-water diagnostic |
| Recovery Hysteresis | `ResourceManager::evaluate()` | `+8 KiB` headroom & `3` consecutive healthy samples | — | — | Prevents flapping |

All safety-critical Core 1 components (`SafetyManager`, `PumpController`, `SensorManager`) are statically allocated and never depend on runtime heap availability.
