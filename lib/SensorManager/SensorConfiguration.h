#ifndef TANKVIEW_SENSOR_CONFIGURATION_H
#define TANKVIEW_SENSOR_CONFIGURATION_H

#include <stdint.h>

#include "HalInterfaces.h"
#include "HalTypes.h"
#include "PressureCalibration.h"
#include "ReedCalibration.h"
#include "SensorConsistency.h"
#include "SensorHealth.h"
#include "SensorTypes.h"
#include "TankModel.h"
#include "app_config.h"
#include "board_config.h"

namespace tankview {
namespace sensors {

struct FloatSwitchConfig {
    bool             enabled;
    hal::PinNumber   pin;
    bool             normallyOpen;         // true = NO, false = NC
    bool             activeHigh;           // electrical active state when switch closes/trips
    hal::TimeMs      debounceMs;
    float            thresholdLevelPct;    // Installed height percentage (e.g., 90%)
    bool             detectsAtOrAbove;     // true: active means >= threshold; false: <= threshold
    FloatSwitchRole  role;
    FloatControlMode controlMode;          // Cable hysteresis vs fixed high/low vs supplementary
    bool             activeMeansFillDemand;  // For CABLE_HYSTERESIS: true if active == low/demand
    uint8_t          chatterMaxTransitions;
    hal::TimeMs      chatterWindowMs;

    static FloatSwitchConfig createDefaultDisabled() {
        FloatSwitchConfig c{};
        c.enabled               = false;
        c.pin                   = board_config::FLOAT_SWITCH_PIN;
        c.normallyOpen          = true;
        c.activeHigh            = false;
        c.debounceMs            = 50UL;
        c.thresholdLevelPct     = 90.0f;
        c.detectsAtOrAbove      = true;
        c.role                  = FloatSwitchRole::HIGH_LEVEL;
        c.controlMode           = FloatControlMode::FIXED_HIGH_LEVEL;
        c.activeMeansFillDemand = false;
        c.chatterMaxTransitions = 8U;
        c.chatterWindowMs       = 2000UL;
        return c;
    }

    static FloatSwitchConfig createFactoryDefault() {
        FloatSwitchConfig c   = createDefaultDisabled();
        c.enabled             = true;
        c.role                = FloatSwitchRole::PRIMARY_THRESHOLD;
        c.controlMode         = FloatControlMode::CABLE_HYSTERESIS;
        c.detectsAtOrAbove    = true;
        c.activeMeansFillDemand = false;  // Active = stop/full; inactive = fill demand (verify on install!)
        return c;
    }
};

struct ResistiveReedConfig {
    bool                              enabled;
    hal::PinNumber                    adcPin;
    hal::TimeMs                       sampleIntervalMs;
    hal::TimeMs                       acquisitionTimeoutMs;
    uint8_t                           medianWindow;
    uint8_t                           averageWindow;
    float                             hysteresisMv;
    float                             maxNoiseSpreadMv;
    float                             stabilityToleranceMv;
    uint8_t                           stepDebounceSamples;
    calibration::ReedCalibrationTable calibration;

    static ResistiveReedConfig createDefaultDisabled() {
        ResistiveReedConfig c{};
        c.enabled              = false;
        c.adcPin               = board_config::REED_SENSOR_PIN;
        c.sampleIntervalMs     = 200UL;
        c.acquisitionTimeoutMs = 2000UL;
        c.medianWindow         = 5U;
        c.averageWindow        = 4U;
        c.hysteresisMv         = 35.0f;
        c.maxNoiseSpreadMv     = 180.0f;
        c.stabilityToleranceMv = 25.0f;
        c.stepDebounceSamples  = 2U;
        c.calibration          = calibration::ReedCalibrationTable::createEmpty();
        return c;
    }
};

struct PressureHx710Config {
    bool                                 enabled;
    hal::PinNumber                       doutPin;
    hal::PinNumber                       sckPin;
    hal::Hx710bMode                      hx710bMode;           // Confirmed HX710B (25 or 27 pulses)
    hal::TimeMs                          sampleIntervalMs;
    hal::TimeMs                          dataReadyTimeoutMs;
    uint8_t                              medianWindow;
    float                                ewmaAlpha;
    float                                maxNoiseSpreadPa;
    float                                stabilityTolerancePa;
    float                                maxPlausibleRatePaPerSec;
    float                                leakSuspectDropPa;    // Sustained drop threshold
    uint16_t                             leakSuspectSamples;   // Consecutive slow drops
    calibration::PressureCalibrationData calibration;

    static PressureHx710Config createDefaultDisabled() {
        PressureHx710Config c{};
        c.enabled                  = false;
        c.doutPin                  = board_config::PRESSURE_DATA_PIN;
        c.sckPin                   = board_config::PRESSURE_CLK_PIN;
        c.hx710bMode               = hal::Hx710bMode::DIFF_10HZ;  // 25 pulses @ 10 Hz
        c.sampleIntervalMs         = 200UL;
        c.dataReadyTimeoutMs       = 1500UL;
        c.medianWindow             = 5U;
        c.ewmaAlpha                = 0.30f;
        c.maxNoiseSpreadPa         = 800.0f;
        c.stabilityTolerancePa     = 120.0f;
        c.maxPlausibleRatePaPerSec = 5000.0f;
        c.leakSuspectDropPa        = 250.0f;
        c.leakSuspectSamples       = 20U;
        c.calibration              = calibration::PressureCalibrationData::createUncalibrated();
        return c;
    }
};

// Storage-ready top-level configuration supporting all 8 operating combinations:
//  1. Pressure only             5. Reed + Float
//  2. Reed only                 6. Pressure + Reed
//  3. Float only                7. Pressure + Reed + Float
//  4. Pressure + Float          8. No configured sensors (sensorless)
struct SensorSystemConfiguration {
    uint16_t                schemaVersion;
    SensorType              primaryType;
    SensorType              secondaryType;
    SensorType              thresholdType;

    bool                    allowSimulatedSource;   // MUST remain false in production
    bool                    installationVerified;   // False until physical commissioning verified

    FloatSwitchConfig       floatConfig;
    ResistiveReedConfig     reedConfig;
    PressureHx710Config     pressureConfig;

    SensorHealthThresholds  healthThresholds;
    ConsistencyConfig       consistencyConfig;
    tank::TankConfiguration tankConfig;

    // Explicit sensorless configuration (used by sensorless operating tests / NONE selection).
    static SensorSystemConfiguration createUnconfigured() {
        SensorSystemConfiguration cfg{};
        cfg.schemaVersion        = 1U;
        cfg.primaryType          = SensorType::NONE;
        cfg.secondaryType        = SensorType::NONE;
        cfg.thresholdType        = SensorType::NONE;
        cfg.allowSimulatedSource = false;
        cfg.installationVerified = false;
        cfg.floatConfig          = FloatSwitchConfig::createDefaultDisabled();
        cfg.reedConfig           = ResistiveReedConfig::createDefaultDisabled();
        cfg.pressureConfig       = PressureHx710Config::createDefaultDisabled();
        cfg.healthThresholds     = {app_config::SENSOR_FAULT_CONFIRM_DEFAULT,
                                    app_config::SENSOR_RECOVERY_CONFIRM_DEFAULT,
                                    app_config::SENSOR_DEFAULT_STALE_MS,
                                    2U};
        cfg.consistencyConfig    = {10.0f, 5.0f, 5.0f, app_config::SENSOR_DEFAULT_STALE_MS, 3U};
        cfg.tankConfig           = tank::TankConfiguration::createUnconfigured();
        return cfg;
    }

    // Phase 4 Section 4 Factory Default:
    //  - Primary sensor: FLOAT_SWITCH (enabled)
    //  - Secondary sensor: NONE (reed & pressure disabled)
    //  - Installation verification: incomplete (physical pump activation prohibited)
    static SensorSystemConfiguration createFactoryDefault() {
        SensorSystemConfiguration cfg = createUnconfigured();
        cfg.primaryType               = SensorType::FLOAT_SWITCH;
        cfg.secondaryType             = SensorType::NONE;
        cfg.thresholdType             = SensorType::NONE;
        cfg.installationVerified      = false;
        cfg.floatConfig               = FloatSwitchConfig::createFactoryDefault();
        cfg.reedConfig.enabled        = false;
        cfg.pressureConfig.enabled    = false;
        return cfg;
    }
};

}  // namespace sensors
}  // namespace tankview

#endif  // TANKVIEW_SENSOR_CONFIGURATION_H
