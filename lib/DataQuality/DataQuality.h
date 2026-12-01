#ifndef TANKVIEW_DATA_QUALITY_H
#define TANKVIEW_DATA_QUALITY_H

#include <stdint.h>

#include "PumpTypes.h"
#include "SensorTypes.h"
#include "TimeTypes.h"

namespace tankview {
namespace storage {

// Historical data quality classification (Phase 6 Section 20).
enum class DataQuality : uint8_t {
    VALID = 0,
    DEGRADED,
    INCOMPLETE,
    INVALID,
    SIMULATED
};

inline const char* dataQualityToStr(DataQuality q) {
    switch (q) {
        case DataQuality::VALID:
            return "VALID";
        case DataQuality::DEGRADED:
            return "DEGRADED";
        case DataQuality::INCOMPLETE:
            return "INCOMPLETE";
        case DataQuality::INVALID:
            return "INVALID";
        case DataQuality::SIMULATED:
            return "SIMULATED";
        default:
            return "UNKNOWN";
    }
}

// Separates timing/duration learning eligibility (e.g. normal float switch cycles)
// from volumetric fill-rate learning eligibility (requires calibrated continuous/discrete + TankModel).
struct LearningEligibility {
    bool timingLearningEligible;
    bool volumetricLearningEligible;
    bool cloudSyncEligible;
};

struct SessionQualityInput {
    bool                       simulated;
    bool                       normalCompletion;
    bool                       interrupted;
    bool                       faultEncountered;
    bool                       configChangedDuringSession;
    bool                       sensorSourceChanged;
    bool                       calibrationValid;
    bool                       tankVolumeCalibrated;
    bool                       hasStartAndEndLevels;
    bool                       hasValidTiming;
    sensors::SensorType        sensorType;
    sensors::SensorHealthState sensorHealthStart;
    sensors::SensorHealthState sensorHealthStop;
};

inline DataQuality classifySessionQuality(const SessionQualityInput& in) {
    if (in.simulated) {
        return DataQuality::SIMULATED;
    }
    if (in.interrupted || !in.hasValidTiming) {
        return DataQuality::INCOMPLETE;
    }
    if (!in.calibrationValid || in.faultEncountered || in.configChangedDuringSession ||
        in.sensorHealthStart == sensors::SensorHealthState::FAULTY ||
        in.sensorHealthStop == sensors::SensorHealthState::FAULTY) {
        return DataQuality::INVALID;
    }
    if (!in.normalCompletion || in.sensorSourceChanged ||
        in.sensorHealthStart != sensors::SensorHealthState::HEALTHY ||
        in.sensorHealthStop != sensors::SensorHealthState::HEALTHY) {
        return DataQuality::DEGRADED;
    }
    return DataQuality::VALID;
}

inline LearningEligibility evaluateSessionLearningEligibility(const SessionQualityInput& in,
                                                              DataQuality quality) {
    LearningEligibility e{false, false, false};
    // Simulated data MUST NEVER contaminate future production prediction models!
    if (in.simulated || quality == DataQuality::SIMULATED) {
        return e;
    }
    e.cloudSyncEligible = (quality != DataQuality::INVALID);

    if (quality != DataQuality::VALID) {
        return e;
    }

    // Normal float-switch, reed, or pressure sessions with valid timing can inform duration learning.
    e.timingLearningEligible = in.normalCompletion && in.hasValidTiming && !in.faultEncountered &&
                               !in.interrupted && in.calibrationValid;

    // Volumetric fill-rate learning additionally requires calibrated continuous/discrete levels + volume.
    e.volumetricLearningEligible = e.timingLearningEligible &&
                                   (in.sensorType == sensors::SensorType::PRESSURE_HX710 ||
                                    in.sensorType == sensors::SensorType::RESISTIVE_REED) &&
                                   in.hasStartAndEndLevels && in.tankVolumeCalibrated;
    return e;
}

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_DATA_QUALITY_H
