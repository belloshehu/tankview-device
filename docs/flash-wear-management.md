# TankView 2.0 — Flash Wear Management & ESP32 Resource Discipline (Phase 6)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 6 Implemented  
**Primary Implementation**: `lib/StorageManager/StorageManager.cpp`, `lib/StorageManager/NvsKeyValueStore.cpp`, `lib/Statistics/OperationalStatistics.cpp`

---

## 1. SPI NOR Flash Endurance Reality on ESP32

Standard ESP32 SPI NOR flash supports approximately $10^4$ to $10^5$ program/erase cycles per 4 KiB sector. Naive embedded firmware that writes every ADC sample or updates NVS on every control loop tick can wear out flash within months and cause repeated SPI flash-cache stalls.

TankView 2.0 enforces seven concrete wear-reduction controls:
1. **No Raw ADC Logging**: Raw `100–250 ms` ADC samples from reed or HX710B sensors are **never** written to flash. Water levels are recorded only periodically (`300 s` default), on significant level change (`>= 2.0%`), or on state transitions (pump start/stop, threshold crossing, source change, fault).
2. **RAM Queue + Scheduled Batch Flush**: Routine historical records enqueue into a fixed 24-entry DRAM ring (`~6 KiB` bounded footprint) and flush to LittleFS every `30 s` (or when high-water threshold is reached), amortizing LittleFS metadata updates.
3. **Unchanged-Blob Write Suppression**: `NvsKeyValueStore::putBytes()` compares incoming bytes against the existing NVS value and **skips the flash write entirely** when identical.
4. **Periodic Statistics Checkpointing**: `OperationalStatistics` accumulates counters in DRAM and writes to NVS only every `600 s` (`10 min`) when dirty, or on clean shutdown/major session milestones.
5. **Bounded Segment Rotation (`16 KiB` × `3`)**: LittleFS dynamically spreads block allocations across the `512 KiB` `datafs` partition (`25%` free headroom preserved by the `75%` retention cap).
6. **Zero Flash I/O in Emergency Shutdown**: `SafetyManager::ImmediateShutdownFn` de-energizes the pump relay (`GPIO25`) and updates RAM state without performing any blocking NVS or LittleFS write.
7. **Wear Telemetry Tracking**: `StorageTelemetrySnapshot` reports `kvWriteCount`, `kvBytesWritten`, `fsWriteCount`, `fsBytesWritten`, and `lastFlushDurationUs` for field monitoring.

---

## 2. Estimated Flash Write Volume & Endurance Projection

| Workload Component | Est. Writes / Day | Est. Bytes / Day | Target Tier |
|---|---:|---:|---|
| Pump session start marker + finalization clear | `16 – 24` | `~1.5 KiB` | NVS (`32 KiB`) |
| Operational statistics checkpoint (`10 min` when dirty) | `<= 144` (typically `10–30`) | `~1 – 6 KiB` | NVS (`32 KiB`) |
| Config / calibration edits | `< 1` | `< 0.5 KiB` | NVS (`32 KiB`) |
| Historical logs (float-only default) | `~20 – 40` flushes | `~2 – 5 KiB` | LittleFS `datafs` (`512 KiB`) |
| Historical logs (continuous pressure/reed) | `~200 – 350` flushes | `~32 – 36 KiB` | LittleFS `datafs` (`512 KiB`) |

Even under continuous-sensor operation (~`36 KiB/day` across a `512 KiB` wear-leveled `datafs` partition with `~128 KiB` free headroom), average sector erase turnover is **< 0.1 cycles/day (< 40 cycles/year)** — providing multi-decade theoretical flash margin (> 250× below a conservative `10,000`-cycle endurance floor). *Note: Physical flash wear/stall timing remains pending Phase 18 bench hardware measurement.*

---

## 3. Queue Exhaustion & Backpressure Policy

When the `24`-entry RAM write queue is full (e.g., transient filesystem busy or high event burst):
- **Critical safety records** (`FAULT_RECORD`, `SAFETY_EVENT`, `PUMP_SESSION`) take priority; if necessary, the oldest non-critical periodic water-level sample is evicted rather than dropping a critical session or fault record.
- Evicted/dropped non-critical records increment `droppedNonCriticalWrites` in `StorageTelemetrySnapshot` for transparent diagnostics.
- Queue exhaustion **never blocks** sensor sampling, safety evaluation, or pump emergency stop.
