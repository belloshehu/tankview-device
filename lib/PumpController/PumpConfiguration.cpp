#include "PumpConfiguration.h"

#include <math.h>

namespace tankview {
namespace pump {

PumpConfiguration PumpConfiguration::createSafeDefault() {
    PumpConfiguration cfg{};
    cfg.defaultMode             = PumpMode::OFF;
    cfg.autoStartThresholdPct   = 25.0f;
    cfg.autoStopThresholdPct    = 90.0f;
    cfg.thresholdBasis          = ThresholdBasis::FLOAT_SWITCH_STATE;
    cfg.maxContinuousRuntimeSec = app_config::PUMP_DEFAULT_MAX_RUNTIME_SEC;
    cfg.maxManualRuntimeSec     = app_config::PUMP_DEFAULT_MAX_MANUAL_SEC;
    cfg.minRestartIntervalSec   = app_config::PUMP_DEFAULT_MIN_RESTART_SEC;
    cfg.startConfirmMs          = app_config::PUMP_DEFAULT_START_CONFIRM_MS;
    cfg.stopConfirmMs           = app_config::PUMP_DEFAULT_STOP_CONFIRM_MS;
    cfg.sensorFreshnessLimitMs  = app_config::SENSOR_DEFAULT_STALE_MS;
    cfg.stopOnSensorFault       = true;
    cfg.powerRestorePolicy      = PowerRestorePolicy::STAY_OFF_SAFE;
    cfg.autoRestartEnabled      = false;
    cfg.faultResetPolicy        = FaultResetPolicy::EXPLICIT_AUTHORIZED_ONLY;
    cfg.dailyMaxRuntimeSec      = app_config::PUMP_DEFAULT_DAILY_RUNTIME_SEC;
    cfg.maxStartsPerHour        = app_config::PUMP_DEFAULT_MAX_STARTS_PER_HR;
    cfg.manualControlEnabled    = true;
    cfg.predictiveModeEnabled   = false;
    return cfg;
}

PumpConfigError PumpConfiguration::validateGeneral() const {
    if (predictiveModeEnabled) {
        return PumpConfigError::PREDICTIVE_NOT_SUPPORTED;
    }
    if (maxContinuousRuntimeSec == 0UL ||
        maxContinuousRuntimeSec > app_config::PUMP_HARD_MAX_RUNTIME_SEC ||
        maxManualRuntimeSec == 0UL || maxManualRuntimeSec > maxContinuousRuntimeSec) {
        return PumpConfigError::INVALID_RUNTIME_LIMITS;
    }
    if (minRestartIntervalSec < 5UL || minRestartIntervalSec > 3600UL) {
        return PumpConfigError::INVALID_RESTART_INTERVAL;
    }
    if (startConfirmMs > 60000UL || stopConfirmMs > 30000UL) {
        return PumpConfigError::INVALID_CONFIRM_DURATIONS;
    }
    if (sensorFreshnessLimitMs < 500UL || sensorFreshnessLimitMs > 60000UL) {
        return PumpConfigError::INVALID_FRESHNESS_LIMIT;
    }
    if (dailyMaxRuntimeSec > 0UL && dailyMaxRuntimeSec < maxContinuousRuntimeSec) {
        return PumpConfigError::INVALID_RUNTIME_LIMITS;
    }
    return PumpConfigError::NONE;
}

PumpConfigError PumpConfiguration::validateForSensor(
    sensors::SensorType primaryType,
    const sensors::FloatSwitchConfig& floatCfg,
    const calibration::ReedCalibrationTable* reedCal) const {
    const PumpConfigError genErr = validateGeneral();
    if (genErr != PumpConfigError::NONE) {
        return genErr;
    }

    // Float switch with cable mechanical hysteresis does NOT require percentage thresholds.
    if (primaryType == sensors::SensorType::FLOAT_SWITCH) {
        if (floatCfg.controlMode == sensors::FloatControlMode::CABLE_HYSTERESIS) {
            return PumpConfigError::NONE;
        }
        return PumpConfigError::NONE;
    }

    if (primaryType == sensors::SensorType::NONE) {
        return PumpConfigError::NONE;
    }

    // Continuous (pressure) and discrete (reed) sensors require start < stop within [0, 100].
    if (!isfinite(autoStartThresholdPct) || !isfinite(autoStopThresholdPct) ||
        autoStartThresholdPct < 0.0f || autoStopThresholdPct > 100.0f ||
        autoStartThresholdPct >= autoStopThresholdPct) {
        return PumpConfigError::INVALID_THRESHOLDS;
    }

    // For discrete resistive reed ladders, verify thresholds can be reliably implemented
    // given the calibrated step intervals (there must exist at least one step whose upper bound
    // satisfies start and at least one higher step whose upper bound reaches stop).
    if (primaryType == sensors::SensorType::RESISTIVE_REED && reedCal != nullptr &&
        reedCal->isValid()) {
        bool hasStartStep = false;
        bool hasStopStep  = false;
        for (size_t i = 0U; i < reedCal->stepCount; ++i) {
            if (reedCal->steps[i].maxLevelPercent <= autoStartThresholdPct) {
                hasStartStep = true;
            }
            if (reedCal->steps[i].maxLevelPercent >= autoStopThresholdPct &&
                reedCal->steps[i].minLevelPercent > autoStartThresholdPct) {
                hasStopStep = true;
            }
        }
        if (!hasStartStep || !hasStopStep) {
            return PumpConfigError::UNRESOLVABLE_REED_THRESHOLDS;
        }
    }

    return PumpConfigError::NONE;
}

}  // namespace pump
}  // namespace tankview
