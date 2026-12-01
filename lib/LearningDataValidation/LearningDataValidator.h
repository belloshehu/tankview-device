#ifndef TANKVIEW_LEARNING_DATA_VALIDATOR_H
#define TANKVIEW_LEARNING_DATA_VALIDATOR_H

#include <stdint.h>

#include "DataQuality.h"
#include "HistoricalPayloads.h"
#include "SensorTypes.h"

namespace tankview {
namespace prediction {

struct ValidationContext {
    sensors::SensorType activePrimarySensor;
    uint32_t            activeConfigRevision;
    uint32_t            activeCalibrationRevision;
    bool                tankGeometryValid;
    bool                calibrationValid;
    bool                allowSimulated;  // MUST be false in production!
};

struct SessionEligibilityResult {
    bool eligibleForDuration;
    bool eligibleForFillRate;
    bool eligibleForFloatCycle;
    bool isAbnormal;
    bool rejectedSimulated;
    bool rejectedIncompatible;
};

struct ConsumptionEligibilityResult {
    bool eligibleForVolumetric;
    bool eligibleForLevelPct;
    bool eligibleForTimeOfDay;
    bool eligibleForFloatInterval;
    bool rejectedSimulated;
};

// Centralized Learning Data Validator (Phase 7 Section 11).
// Enforces separate eligibility per model type, strictly excludes SIMULATED records in production,
// and never treats commanded pump operation as verified physical pump operation.
class LearningDataValidator {
public:
    static SessionEligibilityResult validatePumpSession(const storage::PersistedPumpSession& s,
                                                        const ValidationContext& ctx);

    static bool validateFloatTransition(const storage::PersistedFloatTransitionRecord& ft,
                                        storage::DataQuality quality, uint32_t recordConfigRev,
                                        const ValidationContext& ctx);

    static ConsumptionEligibilityResult validateConsumptionObservation(
        const storage::PersistedConsumptionObservation& obs, storage::DataQuality quality,
        uint32_t recordConfigRev, uint32_t recordCalRev, bool wallClockValid,
        const ValidationContext& ctx);
};

}  // namespace prediction
}  // namespace tankview

#endif  // TANKVIEW_LEARNING_DATA_VALIDATOR_H
