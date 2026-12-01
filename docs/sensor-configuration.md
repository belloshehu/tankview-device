# TankView 2.0 — User-Configurable Sensor Selection & Safe Switching Lifecycle

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 4 Implemented (Compile + Native Unity Verified)

---

## 1. Factory Default & User-Selectable Sensor Options

TankView 2.0 ships with the **mechanical float switch (`FLOAT_SWITCH` on `GPIO39`) as the factory-default primary water-level sensor** (`FloatControlMode::CABLE_HYSTERESIS`, `secondaryType = NONE`).

`SensorConfigurationService` ([SensorConfigurationService.h](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/lib/SensorConfiguration/SensorConfigurationService.h)) serves as the **single centralized gateway** for sensor selection shared by the GLCD `MenuManager` (Phase 4) and future Web Dashboard, BLE, Mobile App, and Cloud APIs.

### User-Friendly Sensor Options Exposed
Unsupported future sensor types (`ULTRASONIC`, `ANALOG_PRESSURE`, `CAPACITIVE`, `MODBUS`) are strictly hidden from user selection and rejected by `isUserSelectableSensor()`.

| Enum (`SensorType`) | User-Facing Name | Hardware Pin(s) | Typical Role |
|---|---|---|---|
| `FLOAT_SWITCH` | `Float switch` *(Factory Default)* | `GPIO39` (ADC1 input-only, ext. pull) | Primary (cable-hysteresis / fixed high) or Secondary cross-check |
| `RESISTIVE_REED` | `Reed switch` | `GPIO36` (ADC1_CH0) | Discrete multi-step primary or secondary (requires calibration) |
| `PRESSURE_HX710` | `Pressure sensor` | `GPIO34` DOUT / `GPIO23` SCK (`HX710B`) | Continuous hydrostatic/trapped-air primary or secondary (requires 2-pt cal) |
| `NONE` | `No sensor` | — | Explicitly disables slot (sensorless mode if primary = `NONE`) |

### Pair Validation Rules
- Duplicate primary & secondary selection (e.g., `FLOAT_SWITCH` + `FLOAT_SWITCH`) is rejected (`ConfigServiceResult::DUPLICATE_SENSOR`) except `NONE` + `NONE`.
- Individual per-sensor calibration tables (`floatConfig`, `reedCalibration`, `pressureCalibration`, `tankConfig`) are stored **independently** inside `PersistedSystemConfig` and are **preserved** whenever the user switches primary or secondary sensors.

---

## 2. Sensor Selection Workflow

```mermaid
flowchart TD
    UI["User opens GLCD:\nSensor Settings -> Primary / Secondary Sensor"] --> LIST["Display 4 User-Friendly Options\nwith '*' marker on active selection"]
    LIST --> PICK["User highlights option (SW1)\nand presses Select (SW2)"]
    PICK --> CONF["Confirmation Dialog\n(Default highlighted choice: Cancel)"]
    CONF -- "Cancel / Back" --> ABORT["No change; return to menu"]
    CONF -- "Confirm" --> SVC["SensorConfigurationService::setPrimarySensor()\nor setSecondarySensor()"]
    SVC --> VAL{"Valid & not duplicate?"}
    VAL -- "No" --> ERR["Reject (INVALID_SENSOR_TYPE /\nDUPLICATE_SENSOR); keep prior config"]
    VAL -- "Yes" --> TX["Execute 15-Step Safe Switching Lifecycle"]
    TX --> OK{"All steps succeeded?"}
    OK -- "Yes" --> DONE["Increment configRevision\nEmit config-changed event & tone\nShow 'Primary/Secondary saved'"]
    OK -- "No" --> ROLL["Rollback SensorManager & PumpController\nto previous valid configuration"]
```

---

## 3. Transactional 15-Step Safe Sensor Switching Lifecycle

Switching sensors while the pump is running or without validating the new configuration could cause unsafe pumping. `SensorConfigurationService::applyTransactionalUpdate()` enforces this deterministic 15-step transaction:

```mermaid
flowchart TD
    S1["1. Validate candidate sensor types & no primary/secondary duplicate"] --> S2["2. Synchronize sensor enable flags (only selected slots enabled)"]
    S2 --> S3["3. Validate PumpConfiguration against candidate primary sensor"]
    S3 --> S4["4. Snapshot previous PersistedSystemConfig for rollback"]
    S4 --> S5["5. Command PumpController::enterConfigurationPending()\n(Immediately forces relay OFF & cancels queued starts)"]
    S5 --> S6["6. Verify PumpState == CONFIGURATION_PENDING & relay de-energized"]
    S6 --> S7["7. Finalize any interrupted session with SENSOR_CONFIGURATION_CHANGED"]
    S7 --> S8["8. Reconfigure SensorManager with candidate SensorSystemConfiguration"]
    S8 --> S9{"9. SensorManager\nconfigure() OK?"}
    S9 -- "No" --> RB1["Rollback: restore previous SensorManager\n& PumpController configs; exit CFG_PENDING"]
    S9 -- "Yes" --> S10["10. Apply validated PumpConfiguration & increment configRevision"]
    S10 --> S11["11. Update CRC32 & persist candidate to IConfigurationStorage (NVS)"]
    S11 --> S12{"12. Persistence\nsucceeded?"}
    S12 -- "No" --> RB2["Rollback: restore previous SensorManager\n& PumpController configs; exit CFG_PENDING"]
    S12 -- "Yes" --> S13["13. Commit current_ config in memory & clear corruption flag"]
    S13 --> S14["14. Exit PumpController CONFIGURATION_PENDING -> IDLE / STATE_DISABLED"]
    S14 --> S15["15. Increment configChangeEvents_ & trigger SENSOR_CONFIG_CHANGED indicator"]
```

---

## 4. Factory Reset Behavior

`SensorConfigurationService::factoryReset()` (accessible via `Sensor settings -> Factory reset` behind a deliberate Confirmation dialog):
1. Forces the pump OFF (`enterConfigurationPending()`).
2. Resets `PersistedSystemConfig` to `createFactoryDefault()` (`primaryType = FLOAT_SWITCH`, `secondaryType = NONE`, `operatingModePreference = OFF`, `installationVerified = false`, safe bounded `PumpConfiguration`).
3. Clears NVS overrides via `IConfigurationStorage::erase()` and persists the clean factory-default record.
4. Reinitializes `SensorManager` and `PumpController` safely in `STATE_DISABLED`.
