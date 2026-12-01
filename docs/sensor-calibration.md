# TankView 2.0 — Sensor Calibration Specification

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 3 Implemented

---

## 1. General Calibration Policy

- **No Hardcoded Raw Calibration**: Neither the HX710B pressure driver nor the resistive reed ladder driver hardcodes installation-specific raw ADC values.
- **Uncalibrated Behavior**: Enabled sensors without valid calibration report `CalibrationStatus::UNCALIBRATED` (or `INVALID_CALIBRATION`), `SensorHealthState::CALIBRATION_REQUIRED`, and `measurementValid = false`, while still exposing raw diagnostics (raw 24-bit ADC, calibrated mV, estimated resistance) for field commissioning and GLCD/Serial display.

---

## 2. Resistive Reed Ladder Calibration (`ReedCalibrationTable`)

Each step entry in [ReedCalibration.h](../lib/Calibration/ReedCalibration.h) defines:
- `stepId`, `nominalResistanceOhms`, `expectedVoltageMv`, `minVoltageMv`, `maxVoltageMv`
- `levelPercent`, `minLevelPercent`, `maxLevelPercent`, optional `depthMeters`, optional `volumeLiters`

### Validation Rules
`ReedCalibrationTable::validate()` rejects tables with:
1. Fewer than `2` steps or more than `16` steps (`REED_MAX_CALIBRATION_STEPS`).
2. Invalid divider parameters (`supplyVoltageMv <= 100 mV`, `pullupResistanceOhms <= 0`, inverted saturation limits).
3. `minVoltageMv >= maxVoltageMv`, `expectedVoltageMv` outside `[minVoltageMv, maxVoltageMv]`, or voltages outside `[0, supplyVoltageMv]`.
4. Overlapping voltage windows between any pair of steps.
5. Inconsistent monotonic ordering between voltage and water level (**both increasing-resistance and decreasing-resistance ladders are supported**).

### Endpoint Distinguishability
If step `0` (or `N-1`) intentionally includes `0 V` (short) or `Vcc` (open), `isShortCircuitDistinguishable()` / `isOpenCircuitDistinguishable()` automatically returns `false` so valid tank endpoints are never misclassified as wiring faults.

---

## 3. HX710B / MPS20N0040D Pressure Calibration (`PressureCalibrationData`)

### 3.1 Two-Point Raw ADC to Pascals
Configured via `zeroPressureRaw`, `referencePressureRaw`, `referencePressurePa`, `calibrationTimestampMs`, and `invertedDirection`:
$$P = \frac{\text{raw} - \text{raw}_0}{\text{raw}_{\text{ref}} - \text{raw}_0} \cdot P_{\text{ref}}$$
Zero-span (`raw_ref == raw_0`), non-positive $P_{\text{ref}}$, or polarity mismatches are rejected.

### 3.2 Hydrostatic Water Depth & Trapped-Air Tube Compensation
For direct vented/submersible hydrostatic installations:
$$h = \frac{P}{\rho \cdot g} + h_{\text{offset}}$$
with configurable $\rho = 1000\text{ kg/m}^3$ and $g = 9.80665\text{ m/s}^2$.

> [!WARNING]
> **Trapped-Air Tube Installation Requirements**:
> When an MPS20N0040D sensor measures tank head through a sealed air column (air tube), gas compression inside the dead volume causes a nonlinear pressure-vs-depth curve, and micro-leaks cause slow zero drift over hours/days.
> 1. Use `PressureCalibrationData::useDepthTable = true` with field-measured `(pressurePa, knownDepthMeters)` points to compensate installation nonlinearity directly.
> 2. Perform pneumatic leak testing on all fittings and tubing before commissioning.
> 3. Route tubing with a condensation trap/loop and keep the MPS20N0040D/HX710B module strictly dry and above maximum flood level.

---

## 4. Unresolved Field Calibration Requirements

- Actual TankView V2 reed ladder resistance values, step count, and physical resistor tolerances must be measured on the production reed probe to populate factory default presets (still user-calibratable).
- Actual MPS20N0040D pressure range (`0–40 kPa` provisional), bridge offset drift over temperature, and tubing dead-volume curve must be characterized on bench hardware in Phase 18.
