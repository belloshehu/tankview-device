# TankView 2.0 — Pump-OFF Water Consumption Observations (Phase 6)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 6 Implemented  
**Primary Implementation**: `lib/HistoricalStorage/HistoricalPayloads.h/.cpp`, `lib/StorageManager/StorageManager.cpp`

---

## 1. Observed Net Reduction vs. Verified Household Consumption

Without a dedicated outlet flow meter (currently `PIN_UNASSIGNED` on TankView V2), a drop in tank water level while the pump is OFF reflects **observed net tank-level reduction** — which can include household consumption, evaporation, backflow through a leaking check valve, or pipe leakage.

Phase 6 enforces strict semantic honesty:
- Every observation is recorded as a **Pump-OFF Observation Window** (`PersistedConsumptionObservation`), explicitly storing `observationType` (`NET_LEVEL_DROP_CONTINUOUS`, `NET_LEVEL_DROP_DISCRETE`, `FLOAT_SWITCHING_INTERVAL`, or `FLOW_METER_VERIFIED_FUTURE`).
- **Liters (`volumeDropLiters`) are populated ONLY when a calibrated `TankModel` is configured and continuous/discrete level readings are valid (`hasVolumeDropLiters = true`)**.
- **Float-only systems** never fabricate liters or percentage drops; they record `FLOAT_SWITCHING_INTERVAL` with elapsed time between high-stop and next fill-request when observed within the same boot (or synced wall-clock window).

---

## 2. Persisted Observation Record (`PersistedConsumptionObservation`, `48 B` Payload / `96 B` Frame)

| Field | Type | Description |
|---|---|---|
| `observationType` | `uint8_t` | Continuous drop, discrete drop, float interval, or future flow-meter verified |
| `sensorType` | `uint8_t` | Active primary sensor during the pump-OFF window |
| `windowStartBootId` / `windowEndBootId` | `uint32_t` | Boot IDs verifying monotonic continuity |
| `windowDurationSec` | `uint32_t` | Observation window length (s); `durationKnown` flag indicates validity |
| `hasStartLevelPct` / `startLevelPct` | `bool` / `float` | Level at pump-OFF window start (`false` for float-only) |
| `hasEndLevelPct` / `endLevelPct` | `bool` / `float` | Level at pump-OFF window end (`false` for float-only) |
| `hasVolumeDropLiters` / `volumeDropLiters` | `bool` / `float` | Valid ONLY when `TankModel::isVolumeAvailable()` and continuous/discrete valid |
| `startHourOfDay` / `wallClockValid` | `uint8_t` / `bool` | Populated ONLY when `TimeValidity::VALID_SYNCED` (enables Phase 7 hourly profiling without fabricated clocks) |
| `dataQuality` | `uint8_t` | `VALID`, `DEGRADED`, `INCOMPLETE`, `INVALID`, `SIMULATED` |
| `timingLearningEligible` | `bool` | Eligible for drawdown interval timing models |
| `volumetricLearningEligible` | `bool` | Eligible for volumetric consumption models (`L/h`) |

---

## 3. Edge Cases Handled

- **Sensor Fault During Window**: Marks observation `INVALID` / `DEGRADED` and clears learning eligibility flags.
- **Level Increase While Pump Commanded OFF** (e.g., manual fill, rain harvesting, or stuck solenoid/back-feed): Never clamped silently to zero as consumption; marks `volumetricLearningEligible = false` and records honest observation metadata.
- **Unsynchronized Wall Clock**: `wallClockValid = false` and `startHourOfDay = 255` (sentinel), preventing Phase 7 from bucketing observations into fictitious hours of the day.
