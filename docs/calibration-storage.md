# TankView 2.0 — Independent Sensor Calibration Storage (Phase 6)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 6 Implemented  
**Primary Implementation**: `lib/CalibrationStorage/CalibrationStore.h`, `lib/CalibrationStorage/CalibrationStore.cpp`

---

## 1. Architectural Requirements

TankView 2.0 supports multiple field-selectable water-level sensor technologies (`FLOAT_SWITCH`, `RESISTIVE_REED`, `PRESSURE_HX710`). Calibration persistence follows four strict rules:
1. **Complete Per-Sensor Independence**: Each sensor technology has its own dedicated NVS key inside namespace `"tv_cal"`:
   - `cal_flt` — Float switch calibration & installation metadata
   - `cal_reed` — Resistive reed ladder calibration table & divider parameters
   - `cal_pres` — HX710B pressure/hydrostatic/trapped-air calibration
2. **Non-Destructive Sensor Switching**: Switching the active primary or secondary sensor NEVER erases or overwrites another sensor's calibration record. A technician can temporarily switch from `PRESSURE_HX710` to `FLOAT_SWITCH` and return later with the pressure calibration intact.
3. **Monotonic `calibrationRevision` Tracking**: Every successful calibration update increments that sensor's independent `uint32_t calibrationRevision`. All historical records tag the active `calibrationRevision`, allowing Phase 7 (`PredictionEngine`) to segment learning datasets cleanly when a sensor is recalibrated.
4. **Portable Binary + CRC32 Encoding**: All calibration records are encoded using `BinaryWriter` / `BinaryReader` (little-endian, padding-free) with magic `"TVCL"` (`0x5456434CUL`), schema version `1`, and IEEE 802.3 CRC32 verification. Unchanged records skip NVS writes.

---

## 2. Persisted Calibration Records

### 2.1 Float Switch Calibration (`FloatCalibrationRecord`, Key `"cal_flt"`)
| Field | Type | Description |
|---|---|---|
| `calibrationRevision` | `uint32_t` | Monotonic revision counter for float configuration/calibration |
| `logicMode` | `uint8_t` | `NORMALLY_OPEN` / `NORMALLY_CLOSED` |
| `activeState` | `uint8_t` | `ACTIVE_LOW` / `ACTIVE_HIGH` |
| `orientation` | `uint8_t` | `RISING_ACTIVATES` / `FALLING_ACTIVATES` |
| `role` | `uint8_t` | `CABLE_HYSTERESIS`, `FIXED_HIGH_LEVEL`, `FIXED_LOW_LEVEL`, `SUPPLEMENTARY_HIGH_SAFETY` |
| `debounceMs` | `uint32_t` | Switch debounce interval (ms) |
| `mechanicallySeparatedPositions` | `bool` | Whether physical start/stop levels are separated by tether/deadband |
| `hasKnownStopHeight` / `knownStopHeightMm` | `bool` / `float` | Optional measured physical stop height (mm) |
| `hasKnownStartHeight` / `knownStartHeightMm` | `bool` / `float` | Optional measured physical start height (mm) |
| `hasKnownVolumeAtStop` / `knownVolumeAtStopLiters` | `bool` / `float` | Optional known volume at stop height (L) |
| `installationVerified` | `bool` | Commissioning verification flag |

### 2.2 Resistive Reed Ladder Calibration (`ReedCalibrationRecord`, Key `"cal_reed"`)
| Field | Type | Description |
|---|---|---|
| `calibrationRevision` | `uint32_t` | Monotonic revision counter |
| `calibrated` | `bool` | Validated table present |
| `direction` | `uint8_t` | Increasing or decreasing resistance vs. level |
| `referenceResistorOhms` | `float` | Known divider pull-up/down reference resistor ($\Omega$) |
| `supplyVoltageV` | `float` | Divider excitation voltage (V) |
| `resistanceOnHighSide` | `bool` | Divider topology flag |
| `openCircuitThresholdOhms` | `float` | Open-circuit fault threshold ($\Omega$) |
| `shortCircuitThresholdOhms` | `float` | Short-circuit fault threshold ($\Omega$) |
| `stepCount` | `uint8_t` | Number of configured discrete steps (`<= 16`) |
| `steps[0..stepCount-1]` | Fixed entries | `minResistanceOhms`, `maxResistanceOhms`, `nominalResistanceOhms`, `levelPct`, `depthMm`, `uncertaintyPct` |

### 2.3 Pressure HX710B Calibration (`PressureCalibrationRecord`, Key `"cal_pres"`)
| Field | Type | Description |
|---|---|---|
| `calibrationRevision` | `uint32_t` | Monotonic revision counter |
| `calibrated` | `bool` | Validated calibration present |
| `mode` | `uint8_t` | `HYDROSTATIC_TWO_POINT` or `DIRECT_DEPTH_TABLE` |
| `zeroRawCounts` / `refRawCounts` | `int32_t` | 24-bit HX710B zero and reference raw readings |
| `refPressurePa` | `float` | Known reference pressure (Pa) |
| `sensorOffsetMm` | `float` | Sensor mounting height above tank bottom (mm) |
| `waterDensityKgM3` | `float` | Fluid density $\rho$ (default `1000.0 kg/m³`) |
| `gravityMs2` | `float` | Gravitational acceleration $g$ (`9.80665 m/s²`) |
| `minValidPressurePa` / `maxValidPressurePa` | `float` | Physical plausibility bounds (Pa) |
| `tablePointCount` | `uint8_t` | Direct trapped-air depth calibration points (`<= 12`) |
| `depthTable[0..tablePointCount-1]` | Fixed entries | `rawCounts` (`int32_t`), `depthMm` (`float`) |

---

## 3. Validation & Corruption Handling

- Every `save*()` call validates physical invariants before writing (e.g., valid reed table ordering/non-overlapping ranges, non-zero HX710B span when calibrated). Invalid calibrations are rejected with `StorageResult::INVALID_DATA` and never written to flash.
- Every `load*()` call checks frame header magic, schema version, payload bounds, and IEEE 802.3 CRC32.
- If a calibration blob is corrupted (`CORRUPTED_RECORD`), the affected sensor falls back to an **uncalibrated** state (`calibrated = false`), preventing unsafe level assumptions while keeping the other sensors' calibrations intact.
- Selective reset (`ResetScope::CALIBRATIONS_ONLY`) clears `"tv_cal"` entries without erasing historical logs or safety lockouts.
