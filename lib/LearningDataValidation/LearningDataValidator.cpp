#include "LearningDataValidator.h"

#include "app_config.h"

namespace tankview {
namespace prediction {

SessionEligibilityResult LearningDataValidator::validatePumpSession(
    const storage::PersistedPumpSession& s, const ValidationContext& ctx) {
    SessionEligibilityResult res{};

    // Strictly exclude SIMULATED data from production models
    if (s.dataQuality == storage::DataQuality::SIMULATED && !ctx.allowSimulated) {
        res.rejectedSimulated = true;
        return res;
    }

    // Reject interrupted, invalid, or faulted sessions
    if (s.interrupted || !s.normalCompletion || !s.durationKnown ||
        s.monotonicDurationSec == 0UL ||
        s.monotonicDurationSec > app_config::PUMP_HARD_MAX_RUNTIME_SEC ||
        s.dataQuality == storage::DataQuality::INVALID ||
        s.dataQuality == storage::DataQuality::INCOMPLETE ||
        s.safetyEventCount > 0U ||
        s.stopReason == pump::PumpStopReason::MAXIMUM_RUNTIME_REACHED ||
        s.stopReason == pump::PumpStopReason::EMERGENCY_STOP ||
        s.stopReason == pump::PumpStopReason::SENSOR_FAILURE ||
        s.stopReason == pump::PumpStopReason::SENSOR_STALE ||
        s.stopReason == pump::PumpStopReason::SENSOR_DISAGREEMENT ||
        s.stopReason == pump::PumpStopReason::SAFETY_INTERLOCK ||
        s.stopReason == pump::PumpStopReason::POWER_INTERRUPTION ||
        s.stopReason == pump::PumpStopReason::CONFIGURATION_INVALID) {
        res.isAbnormal = true;
        return res;
    }

    // Reject degraded sensor health at start or stop
    if (s.sensorHealthStart != sensors::SensorHealthState::HEALTHY ||
        s.sensorHealthStop != sensors::SensorHealthState::HEALTHY) {
        res.isAbnormal = true;
        return res;
    }

    // Validate configuration & calibration compatibility
    if (ctx.activePrimarySensor != sensors::SensorType::NONE &&
        s.configuredPrimarySensor != ctx.activePrimarySensor) {
        res.rejectedIncompatible = true;
        return res;
    }
    if (ctx.activeConfigRevision != 0U && s.configRevision != 0U &&
        s.configRevision != ctx.activeConfigRevision) {
        res.rejectedIncompatible = true;
        return res;
    }
    if (ctx.activeCalibrationRevision != 0U && s.calibrationRevision != 0U &&
        s.calibrationRevision != ctx.activeCalibrationRevision) {
        res.rejectedIncompatible = true;
        return res;
    }

    // Separate eligibility by capability
    if (s.timingLearningEligible) {
        res.eligibleForDuration = true;
        if (s.configuredPrimarySensor == sensors::SensorType::FLOAT_SWITCH) {
            res.eligibleForFloatCycle = true;
        }
    }

    if (s.volumetricLearningEligible && ctx.tankGeometryValid && ctx.calibrationValid &&
        s.estimatedVolumeDeltaLiters.hasValue() && s.estimatedVolumeDeltaLiters.value > 0.0f &&
        (s.configuredPrimarySensor == sensors::SensorType::PRESSURE_HX710 ||
         s.configuredPrimarySensor == sensors::SensorType::RESISTIVE_REED)) {
        res.eligibleForFillRate = true;
    }

    return res;
}

bool LearningDataValidator::validateFloatTransition(
    const storage::PersistedFloatTransitionRecord& ft, storage::DataQuality quality,
    uint32_t recordConfigRev, const ValidationContext& ctx) {
    if (quality == storage::DataQuality::SIMULATED && !ctx.allowSimulated) {
        return false;
    }
    if (quality == storage::DataQuality::INVALID || quality == storage::DataQuality::INCOMPLETE) {
        return false;
    }
    if (!ft.measurementValid || !ft.timeSincePrevKnown || ft.timeSincePrevSec == 0UL) {
        return false;
    }
    if (ft.observationKind == storage::FloatObservationKind::EXCESSIVE_SWITCHING ||
        ft.observationKind == storage::FloatObservationKind::INCOMPLETE_CYCLE) {
        return false;
    }
    if (ft.sensorHealth != sensors::SensorHealthState::HEALTHY) {
        return false;
    }
    if (ctx.activeConfigRevision != 0U && recordConfigRev != 0U &&
        recordConfigRev != ctx.activeConfigRevision) {
        return false;
    }
    return true;
}

ConsumptionEligibilityResult LearningDataValidator::validateConsumptionObservation(
    const storage::PersistedConsumptionObservation& obs, storage::DataQuality quality,
    uint32_t recordConfigRev, uint32_t recordCalRev, bool wallClockValid,
    const ValidationContext& ctx) {
    ConsumptionEligibilityResult res{};

    if (quality == storage::DataQuality::SIMULATED && !ctx.allowSimulated) {
        res.rejectedSimulated = true;
        return res;
    }
    if (quality == storage::DataQuality::INVALID || quality == storage::DataQuality::INCOMPLETE) {
        return res;
    }
    if (obs.observationDurationSec < 60UL ||
        obs.sensorHealth != sensors::SensorHealthState::HEALTHY) {
        return res;
    }
    if (ctx.activeConfigRevision != 0U && recordConfigRev != 0U &&
        recordConfigRev != ctx.activeConfigRevision) {
        return res;
    }
    if (ctx.activeCalibrationRevision != 0U && recordCalRev != 0U &&
        recordCalRev != ctx.activeCalibrationRevision) {
        return res;
    }

    if (obs.floatIntervalOnly || obs.sensorType == sensors::SensorType::FLOAT_SWITCH) {
        res.eligibleForFloatInterval = true;
        return res;
    }

    if (obs.observedNetVolumeReductionLiters.hasValue() &&
        obs.observedNetVolumeReductionLiters.value >= 0.0f && ctx.tankGeometryValid &&
        ctx.calibrationValid) {
        res.eligibleForVolumetric = true;
        res.eligibleForTimeOfDay  = wallClockValid;
    }

    if (obs.startLevelPct.hasValue() && obs.endLevelPct.hasValue() &&
        obs.startLevelPct.value >= obs.endLevelPct.value) {
        res.eligibleForLevelPct = true;
    }

    return res;
}

}  // namespace prediction
}  // namespace tankview
