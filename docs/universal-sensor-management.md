# TankView 2.0 — Universal Sensor Management Architecture

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 4 Updated (Factory-Default Float Switch + SensorConfigurationService Active)

---

## 1. Overview & Design Goals

The Universal Sensor Management subsystem (`lib/SensorManager/`, `lib/Sensors/`, `lib/SignalProcessing/`, `lib/Calibration/`, `lib/TankModel/`) decouples physical water-level sensing technologies from downstream pump control, safety supervision, predictive intelligence, display rendering, and web telemetry.

Key guarantees:
- **Unified Data Model**: All sensor drivers emit `SensorMeasurement` structs using `OptionalValue<T>` so unavailable fields are never represented as `0` (distinguishing an empty tank from a disconnected sensor).
- **Resolution Honesty**: Distinguishes `CONTINUOUS`, `DISCRETE`, `BINARY_THRESHOLD`, `ESTIMATED`, and `UNKNOWN` measurements and tags every reading with `MEASURED`, `ESTIMATED`, `SIMULATED`, or `UNKNOWN`.
- **Factory Default & Safe Runtime Selection (Phase 4)**: Out of the box (`SensorSystemConfiguration::createFactoryDefault()`), TankView 2.0 configures the mechanical **`FLOAT_SWITCH` (`GPIO39`, `FloatControlMode::CABLE_HYSTERESIS`)** as primary sensor and `NONE` as secondary (`installationVerified = false`). Runtime sensor switching is routed exclusively through `SensorConfigurationService` (`lib/SensorConfiguration/`), which preserves per-sensor calibrations and forces `PumpController` into `CONFIGURATION_PENDING` (relay OFF) during reconfiguration. Uncalibrated sensors never report `measurementValid = true`, and simulated sources are rejected unless `allowSimulatedSource == true`.
- **Zero Direct Pump Authority**: Neither sensor drivers nor `SensorManager` can energize or alter the pump relay. All pump commands route exclusively through `PumpController` (`lib/PumpController/`) vetted by `ISafetyAuthorizer` (and `GPIO25` remains safety-locked OFF throughout Phase 4 pending Phase 5 & hardware safety verification).

---

## 2. Acquisition & Normalization Pipeline

```mermaid
flowchart LR
    subgraph HW["Board HAL (lib/Board)"]
        ADC["Esp32Adc / MockAdc\nGPIO36 (ADC1_CH0)"]
        HX["Esp32Hx710Bus / MockHx710Bus\nGPIO34 DOUT / GPIO23 SCK"]
        IO["Esp32Gpio / MockGpio\nGPIO39 (Ext Pull)"]
    end

    subgraph DRV["Sensor Drivers (lib/Sensors)"]
        REED["ResistiveReedSensor\nMedian -> MovingAvg -> R=f(V) -> Step Table"]
        PRES["PressureHx710Sensor\nNon-Blocking DRDY -> 24-bit -> Median -> EWMA -> 2-Pt Cal"]
        FLT["FloatSwitchSensor\nPolarity -> NO/NC -> Debounce -> Chatter Guard"]
    end

    subgraph NORM["Normalization & Supervision (lib/SensorManager)"]
        TANK["TankModel\nDepth -> Depth % & Volume L"]
        HLTH["SensorHealthTracker\n9-State Health & Freshness"]
        CONS["SensorConsistencyEvaluator\nMulti-Resolution Agreement"]
        SEL["Active Source Selector\nPrimary -> Secondary -> Threshold -> Sensorless"]
        EVT["SensorEventQueue\n24-Entry Bounded Ring Buffer"]
    end

    ADC --> REED
    HX --> PRES
    IO --> FLT
    REED & PRES & FLT --> TANK --> HLTH --> CONS --> SEL --> EVT
```

---

## 3. Supported Operating Configurations

`SensorSystemConfiguration` supports all 8 customer configurations without firmware recompilation:

| # | Primary Slot | Secondary Slot | Threshold Slot | Active Measurement Category |
|---|---|---|---|---|
| 1 | `PRESSURE_HX710` | `NONE` | `NONE` | `CONTINUOUS` |
| 2 | `RESISTIVE_REED` | `NONE` | `NONE` | `DISCRETE` (interval exposed) |
| 3 | `FLOAT_SWITCH` | `NONE` | `NONE` | `BINARY_THRESHOLD` (no invented %) |
| 4 | `PRESSURE_HX710` | `NONE` | `FLOAT_SWITCH` | `CONTINUOUS` + cross-check |
| 5 | `RESISTIVE_REED` | `NONE` | `FLOAT_SWITCH` | `DISCRETE` + cross-check |
| 6 | `PRESSURE_HX710` | `RESISTIVE_REED` | `NONE` | `CONTINUOUS` with discrete backup |
| 7 | `PRESSURE_HX710` | `RESISTIVE_REED` | `FLOAT_SWITCH` | Triple-sensor consistency + failover |
| 8 | `NONE` | `NONE` | `NONE` | `UNKNOWN` (foundational sensorless state) |

Future sensor types (`ULTRASONIC`, `ANALOG_PRESSURE`, `CAPACITIVE`, `MODBUS`) are explicitly rejected by `SensorManager::configure()` until their hardware and concrete drivers are implemented.

---

## 4. Redundancy, Consistency & Source Selection

```mermaid
flowchart TD
    START["SensorManager::poll()"] --> POLL["Non-blocking poll & freshness check\non Primary, Secondary, Threshold"]
    POLL --> CONS{"2+ fresh valid\nsensors?"}
    CONS -- "No" --> SEL
    CONS -- "Yes" --> CMP["Resolution-aware comparison\n(no blind averaging)"]
    CMP --> AGREE{"Consistent?"}
    AGREE -- "Yes" --> CLR["Clear discrepancy"] --> SEL
    AGREE -- "No" --> PERS{"Confirmed for N\nsamples?"}
    PERS -- "No" --> SEL
    PERS -- "Yes" --> CULP{"3 sensors &\n2 agree?"}
    CULP -- "Yes" --> MARK1["Flag dissenting slot SUSPECT\nEmit DISCREPANCY_DETECTED"] --> SEL
    CULP -- "No (2-way tie)" --> MARK2["Mark unresolved disagreement\nFlag participants SUSPECT"] --> SEL

    SEL{"Primary trusted\n& calibrated?"}
    SEL -- "Yes" --> USE_P["Select PRIMARY"]
    SEL -- "No" --> SEC{"Secondary trusted\n& calibrated?"}
    SEC -- "Yes" --> USE_S["Select SECONDARY\nEmit SOURCE_CHANGED"]
    SEC -- "No" --> THR{"Threshold trusted\n& calibrated?"}
    THR -- "Yes" --> USE_T["Select THRESHOLD\n(Binary bounds only)"]
    THR -- "No" --> SLESS["Enter Sensorless State:\nLVL = UNKNOWN\nPreserve lastValid + age\nEmit ALL_UNAVAILABLE"]
```

### Foundational Sensorless Operating State
When no configured sensor produces a valid, calibrated, fresh reading:
- `activeMeasurement_` reports `category = UNKNOWN`, `source = UNKNOWN`, `measurementValid = false`, `waterLevelPct = none()`.
- `SensorlessStatus` separately preserves `lastValidMeasurement`, `lastValidAgeMs`, `unavailableReason`, and `predictiveFallbackEvaluated = false` (Phase 7 will consume this state).
- Neither `SensorManager` nor the GLCD fabricates artificial water percentages or starts the pump.
