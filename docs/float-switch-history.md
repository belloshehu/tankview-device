# TankView 2.0 — Float Switch Historical Recording (Phase 6)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 6 Implemented  
**Primary Implementation**: `lib/HistoricalStorage/HistoricalPayloads.h/.cpp`, `lib/StorageManager/StorageManager.cpp`

---

## 1. Honesty & Physical Capability Principle

`FLOAT_SWITCH` (`GPIO39`) is TankView 2.0's **factory-default water-level sensor**. Because a mechanical float switch provides binary threshold states (`FILL_REQUIRED` / `HIGH_STOP` / `BELOW_THRESHOLD` / `AT_OR_ABOVE_THRESHOLD`) rather than continuous percentage depth:
- Phase 6 **NEVER** invents, interpolates, or stores synthetic percentage water levels (`0..100%`) for float-switch-only installations.
- Instead, TankView persists a dedicated **Float Transition History** (`/history/float-transitions/flt_0..2.bin`) capturing timing behavior that enables honest timing-based intelligence in Phase 7 without ever misrepresenting binary contacts as volumetric measurements.

---

## 2. Persisted Float Transition Record (`PersistedFloatTransitionRecord`, `29 B` Payload / `77 B` Frame)

| Field | Type | Description |
|---|---|---|
| `previousState` | `uint8_t` | Prior debounced binary state (`LOW`/`HIGH`/`UNKNOWN`) |
| `newState` | `uint8_t` | Newly verified debounced binary state |
| `floatRole` | `uint8_t` | `CABLE_HYSTERESIS`, `FIXED_HIGH_LEVEL`, `FIXED_LOW_LEVEL`, `SUPPLEMENTARY_HIGH_SAFETY` |
| `pumpRunningAtTransition` | `bool` | Whether pump was commanded ON at transition instant |
| `elapsedSincePreviousSec` | `uint32_t` | Elapsed seconds since prior transition in the **same boot** (`0` if `elapsedKnown == false`) |
| `elapsedKnown` | `bool` | `false` across reboots when monotonic continuity is broken |
| `fillRequestDurationSec` | `uint32_t` | Duration spent requesting fill before reaching high-stop (when known) |
| `interCycleIntervalSec` | `uint32_t` | Elapsed time between consecutive fill-request cycles (proxy for tank drawdown interval) |
| `excessiveSwitchingDetected` | `bool` | Flags chattering / mechanical bounce / rapid cycling fault |
| `incompleteCycle` | `bool` | Marks cycles interrupted by reboot, manual stop, or fault |
| `dataQuality` | `uint8_t` | `VALID`, `DEGRADED`, `INCOMPLETE`, `INVALID`, or `SIMULATED` |
| `timingLearningEligible` | `bool` | `true` only for verified, debounced, non-chattering, non-simulated transitions with known elapsed time |

---

## 3. Recording Rules & Flash Efficiency

1. **Debounced Transitions Only**: Raw contact bounce on `GPIO39` is filtered by `FloatSwitchSensor` before reaching `StorageManager`. Only verified debounced state transitions (or confirmed excessive-switching fault flags) generate records.
2. **Cross-Boot Integrity**: `StorageManager` checks `TimeService::sameBoot()` before computing `elapsedSincePreviousSec` or `interCycleIntervalSec`. Across power cycles without synchronized wall-clock time, `elapsedKnown` is explicitly set to `false` so cross-boot gaps never corrupt timing statistics.
3. **Phase 7 Consumption**: `LearningDataRepository::queryFloatTransitions()` returns paginated, verified float transitions filtered by `configRevision` and `calibrationRevision` while strictly excluding `SIMULATED` records.
