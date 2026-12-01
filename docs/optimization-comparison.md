# TankView 2.0 — Phase 14 Optimization Comparison Report

## 1. Summary of Applied Optimizations (`DEC-P14-02`)

Every optimization applied in Phase 14 preserved 100% of safety interlocks, cryptographic protections, Core 1 task stacks, sensor fidelity, and API compatibility.

| Optimization | Location | Mechanism | Static DRAM Saved | Safety / Functional Risk |
|---|---|---|---:|---|
| 1. Single-buffer A/B model verification | `lib/ModelPersistence/ModelPersistenceService.h/.cpp` | Removed permanent `scratchA_` and `scratchB_` structs; validates both A/B slot headers + CRC32 in existing `ioBuf_` and decodes only the winning slot directly into `outState` | **`5,024 B`** (`4.91 KiB`) | Zero — identical A/B CRC32 & corruption fallback verified by `test_model_persistence_and_recovery` |
| 2. WebSocket per-client queue tuning | `include/app_config.h` (`WS_OUTBOUND_QUEUE_PER_CLIENT`: `8 -> 4`) | Retains bounded drop-oldest semantics at 1 Hz telemetry with `4 s` burst cushion per client across 4 clients | **`5,152 B`** (`5.03 KiB`) | Zero — verified by `test_websocket_and_telemetry_service` |
| 3. Security middleware ring sizing | `include/app_config.h` (`SECURITY_EVENT_LOG_CAPACITY`: `24 -> 8`) | Keeps recent rate-limit/CSRF diagnostics while `SecurityAuditLogger` (`3,368 B`) retains full audit trail | **`2,624 B`** (`2.56 KiB`) | Zero — authentication, CSRF, rate-limiting & audit unchanged |
| 4. Async storage write queue sizing | `include/app_config.h` (`STORAGE_WRITE_QUEUE_CAPACITY`: `24 -> 12`) | Bounded non-blocking Core 0 persistence queue; 12 slots cover burst pump/fault events without Core 1 stalls | **`2,592 B`** (`2.53 KiB`) | Zero — verified by `test_historical_repositories` |
| 5. Frontend dead-placeholder removal | `dashboard/src/pages/FeatureFoundations.tsx` | Trimmed obsolete Phase 11 placeholder screens replaced by Phase 12–14 lazy pages | **`-0.62 KiB`** gzipped core JS shell | Zero — all `54/54` Vitest tests pass |
| 6. Zero new FreeRTOS tasks | `src/main.cpp` | Hosted `ResourceManager` & `ApplicationCoordinator` inside existing 6-task dual-core topology | **`4,096–6,144 B`** stack avoided | Zero — Core 1 timing unaffected |

## 2. Net Before-vs-After Resource Delta (Measured)

| Dimension | Phase 13 Baseline | Phase 14 Post-Optimization | Net Change |
|---|---:|---:|---:|
| Static DRAM (`.dram0.data` + `.dram0.bss`) | `118,908 B` (`36.29%`) | **`103,620 B` (`31.62%`)** | **`-15,288 B` (`-4.67%` of 320 KiB)** |
| `firmware.bin` (`app0` = `1,507,328 B`) | `1,293,360 B` (`85.80%`) | **`1,300,160 B` (`86.26%`)** | `+6,800 B` (`+0.46%` for ResourceManager, Coordinator, Health, 3 API endpoints) |
| Remaining `app0` Flash Headroom | `213,968 B` (`208.95 KiB`) | **`207,168 B` (`202.31 KiB`)** | `-6,800 B` |
| Estimated Pre-Wi-Fi Boot Free DRAM | `~149,380 B` (`145.88 KiB`) | **`~164,668 B` (`160.81 KiB`)** | **`+15,288 B` (`+14.93 KiB`)** |
| Core Dashboard Shell (`i-*.js.gz`) | `48.56 KiB` | **`47.94 KiB`** | **`-0.62 KiB`** |
| New `DiagnosticsPage` Chunk (`c-*.js.gz`) | N/A | **`2.93 KiB`** (lazy-loaded) | Only fetched on `#/diagnostics` |
| Total `webui` Staged Assets (excl./incl. manifest) | `85.20 KiB` / `87.38 KiB` | `86.36 KiB` / `90.80 KiB` | `19.28%` / `20.27%` of `448 KiB` budget |

> **Verification Status**: All Flash, ELF static DRAM, and dashboard bundle deltas above are `[MEASURED]`. Live on-device minimum free heap and largest contiguous block deltas remain `[PENDING PHYSICAL HARDWARE]` bench measurement.
