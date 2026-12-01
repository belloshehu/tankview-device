#ifndef TANKVIEW_PUMP_CONFIGURATION_H
#define TANKVIEW_PUMP_CONFIGURATION_H

#include <stdint.h>

#include "PumpTypes.h"
#include "ReedCalibration.h"
#include "SensorConfiguration.h"
#include "SensorTypes.h"
#include "app_config.h"

namespace tankview {
namespace pump {

enum class PumpConfigError : uint8_t {
    NONE = 0,
    INVALID_THRESHOLDS,
    UNRESOLVABLE_REED_THRESHOLDS,
    INVALID_RUNTIME_LIMITS,
    INVALID_RESTART_INTERVAL,
    INVALID_CONFIRM_DURATIONS,
    INVALID_FRESHNESS_LIMIT,
    PREDICTIVE_NOT_SUPPORTED
};

// Validated pump control configuration with explicit units (Sec, Ms, Pct).
struct PumpConfiguration {
    PumpMode           defaultMode;
    float              autoStartThresholdPct;
    float              autoStopThresholdPct;
    ThresholdBasis     thresholdBasis;

    uint32_t           maxContinuousRuntimeSec;
    uint32_t           maxManualRuntimeSec;
    uint32_t           minRestartIntervalSec;
    uint32_t           startConfirmMs;
    uint32_t           stopConfirmMs;
    uint32_t           sensorFreshnessLimitMs;

    bool               stopOnSensorFault;
    PowerRestorePolicy powerRestorePolicy;
    bool               autoRestartEnabled;
    FaultResetPolicy   faultResetPolicy;

    uint32_t           dailyMaxRuntimeSec;   // 0 = disabled
    uint8_t            maxStartsPerHour;     // 0 = disabled
    bool               manualControlEnabled;
    bool               predictiveModeEnabled;  // Must remain false in Phase 4

    static PumpConfiguration createSafeDefault();

    PumpConfigError validateGeneral() const;
    PumpConfigError validateForSensor(sensors::SensorType primaryType,
                                      const sensors::FloatSwitchConfig& floatCfg,
                                      const calibration::ReedCalibrationTable* reedCal) const;
};

}  // namespace pump
}  // namespace tankview

#endif  // TANKVIEW_PUMP_CONFIGURATION_H
