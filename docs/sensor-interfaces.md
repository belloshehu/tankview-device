# TankView 2.0 — Sensor Interfaces & Driver Specification

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 3 Implemented

---

## 1. Universal Interface (`IWaterLevelSensor`)

Defined in [IWaterLevelSensor.h](../lib/Sensors/interfaces/IWaterLevelSensor.h). Every sensor driver implements non-blocking acquisition (`poll(nowMs)`), standardized `SensorMeasurement` retrieval, `SensorHealthMetrics` inspection, `CalibrationStatus` reporting, freshness evaluation, and `SensorDiagnostics` formatting.

---

## 2. Implemented TankView V2 Sensor Drivers

### 2.1 Resistive Reed Switch Ladder (`ResistiveReedSensor`)
- **GPIO / Interface**: `GPIO36` (`ADC1_CH0`, input-only, Wi-Fi safe) via `IAdc` (`Esp32Adc` using factory-calibrated `analogReadMilliVolts()` at 11 dB attenuation).
- **Electrical Circuit**: Voltage divider with configurable supply voltage (`3.3 V` provisional) and `3.3 kΩ` pull-up resistor:
  $$V_{\text{adc}} = V_{\text{cc}} \cdot \frac{R_{\text{sensor}}}{R_{\text{pullup}} + R_{\text{sensor}}}, \qquad R_{\text{sensor}} = R_{\text{pullup}} \cdot \frac{V_{\text{adc}}}{V_{\text{cc}} - V_{\text{adc}}}$$
- **Signal Conditioning**: Configurable sampling interval, median filter (spike rejection), moving-average filter (noise spread measurement), stability detector, configurable voltage hysteresis, and step transition debouncing.
- **Output Category**: `MeasurementCategory::DISCRETE` — exposes nominal step level plus `[minPossibleLevelPct, maxPossibleLevelPct]` interval.
- **Faults**: Short circuit / open circuit **only** when electrically distinguishable from calibrated endpoints, ADC saturation, excessive noise, invalid/unrecognized resistance step, invalid/missing calibration.

### 2.2 HX710B Pressure Sensor (`PressureHx710Sensor`)
- **Hardware**: MPS20N0040D-type bridge module paired with **confirmed `HX710B`** 24-bit clocked serial ADC.
- **GPIO / Interface**: `DOUT = GPIO34` (input-only), `SCK = GPIO23` (output) via dedicated `IHx710Bus` (`Esp32Hx710Bus`). **Completely independent of ST7567 GLCD I2C (`GPIO21`/`GPIO22`).**
- **HX710B Protocol**:
  - Non-blocking `isDataReady()` checks `DOUT == LOW` before clocking 24 MSB-first two's-complement bits.
  - Short per-bit critical sections (`portENTER_CRITICAL`) keep SCK HIGH pulses ~1–2 µs so RTOS preemption cannot exceed `60 µs` (which puts HX710B into power-down mode).
  - Selectable `Hx710bMode` extra pulses: `1` extra pulse (`25` total) = differential pressure @ `10 Hz` (default); `2` extra pulses (`26` total) = `DVDD - AVDD` @ `40 Hz`; `3` extra pulses (`27` total) = differential pressure @ `40 Hz`.
- **Signal Conditioning**: 24-bit saturation check (`-8,388,608` / `+8,388,607`), median filter, EWMA filter, noise spread check, stability detector, implausible `dP/dt` guard, and sustained slow-drop `SUSPECTED_PNEUMATIC_LEAK` detector (`faultConfirmed = false`).
- **Output Category**: `MeasurementCategory::CONTINUOUS` (with `±uncertaintyPct` interval). Provisional safe operating range: `0–40 kPa` (configurable; out-of-range readings are rejected, never silently clamped).

### 2.3 Float Switch (`FloatSwitchSensor`)
- **GPIO / Interface**: `GPIO39` (input-only) via `IGpio`. Because ESP32 `GPIO34–39` have **no internal pull-up or pull-down resistors**, `GPIO39` is configured `GPIO_INPUT_FLOATING` and requires an **external pull-up or pull-down resistor on the PCB**.
- **Configuration**: Normally Open (`NO`) or Normally Closed (`NC`), active-HIGH or active-LOW, configurable debounce duration, installation threshold %, orientation (`detectsAtOrAbove` for high-level vs. low-level), role (`PRIMARY_THRESHOLD`, `SECONDARY_THRESHOLD`, `HIGH_LEVEL`, `LOW_LEVEL`, `SOURCE_WATER`), and chatter guard.
- **Output Category**: `MeasurementCategory::BINARY_THRESHOLD` — leaves `waterLevelPct` unset (`none()`) and publishes bounded interval `[thresholdPct, 100%]` or `[0%, thresholdPct]`.
- **Electrical Limitation**: An open float switch and a disconnected/broken wire are electrically indistinguishable on a simple two-wire dry contact; a software-monitored float switch is **not** independent hardware overflow protection.

---

## 3. Future / Unsupported Sensor Types (Phase 3)

`ULTRASONIC`, `ANALOG_PRESSURE`, `CAPACITIVE`, and `MODBUS` are defined in `SensorType` for schema stability, but are explicitly rejected by `SensorManager::configure()` until their hardware interfaces and verified drivers are added. No stub or fake drivers report valid measurements.
