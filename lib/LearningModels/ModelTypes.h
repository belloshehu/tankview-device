#ifndef TANKVIEW_MODEL_TYPES_H
#define TANKVIEW_MODEL_TYPES_H

#include <stdint.h>

#include "HalTypes.h"
#include "SensorTypes.h"

namespace tankview {
namespace prediction {

enum class ModelType : uint8_t {
    FILLING_DURATION = 0,
    FILLING_RATE,
    FLOAT_CYCLE,
    CONSUMPTION
};

enum class ModelState : uint8_t {
    UNTRAINED = 0,
    COLLECTING_DATA,
    LEARNING,
    READY,
    DEGRADED,
    STALE,
    INVALIDATED,
    STATE_DISABLED  // Avoid Arduino DISABLED macro collision
};

enum class ModelInvalidationReason : uint8_t {
    NONE = 0,
    TANK_CONFIG_CHANGED,
    PUMP_CONFIG_CHANGED,
    SENSOR_TYPE_CHANGED,
    CALIBRATION_CHANGED,
    FLOAT_INSTALL_CHANGED,
    SUSTAINED_MODEL_DRIFT,
    CORRUPTED_PERSISTENCE,
    SCHEMA_MISMATCH,
    MANUAL_RESET,
    STALE_EXPIRED
};

inline const char* modelStateToStr(ModelState s) {
    switch (s) {
        case ModelState::UNTRAINED:
            return "UNTRAINED";
        case ModelState::COLLECTING_DATA:
            return "COLLECTING";
        case ModelState::LEARNING:
            return "LEARNING";
        case ModelState::READY:
            return "READY";
        case ModelState::DEGRADED:
            return "DEGRADED";
        case ModelState::STALE:
            return "STALE";
        case ModelState::INVALIDATED:
            return "INVALID";
        case ModelState::STATE_DISABLED:
            return "DISABLED";
        default:
            return "UNKNOWN";
    }
}

inline const char* invalidationReasonToStr(ModelInvalidationReason r) {
    switch (r) {
        case ModelInvalidationReason::NONE:
            return "NONE";
        case ModelInvalidationReason::TANK_CONFIG_CHANGED:
            return "TANK_CHG";
        case ModelInvalidationReason::PUMP_CONFIG_CHANGED:
            return "PUMP_CHG";
        case ModelInvalidationReason::SENSOR_TYPE_CHANGED:
            return "SENS_CHG";
        case ModelInvalidationReason::CALIBRATION_CHANGED:
            return "CAL_CHG";
        case ModelInvalidationReason::FLOAT_INSTALL_CHANGED:
            return "FLT_CHG";
        case ModelInvalidationReason::SUSTAINED_MODEL_DRIFT:
            return "DRIFT";
        case ModelInvalidationReason::CORRUPTED_PERSISTENCE:
            return "CORRUPT";
        case ModelInvalidationReason::SCHEMA_MISMATCH:
            return "SCHEMA";
        case ModelInvalidationReason::MANUAL_RESET:
            return "RESET";
        case ModelInvalidationReason::STALE_EXPIRED:
            return "STALE";
        default:
            return "UNKNOWN";
    }
}

struct ModelCapabilityFlags {
    bool supportsFillingDuration;
    bool supportsVolumetricFillRate;
    bool supportsContinuousLevelEstimate;
    bool supportsIntervalLevelEstimate;
    bool supportsFloatCycleTiming;
    bool supportsVolumetricConsumption;
    bool supportsTimeOfDayPatterns;
    bool supportsTimeToFull;
    bool supportsTimeToRefill;
};

struct ModelMetadata {
    uint16_t                modelId;
    uint32_t                modelRevision;
    ModelType               modelType;
    ModelState              state;
    sensors::SensorType     sensorType;
    uint32_t                configRevision;
    uint32_t                calibrationRevision;
    uint32_t                trainingSampleCount;
    float                   effectiveSampleCount;
    uint32_t                outlierCount;
    uint32_t                abnormalCount;
    hal::TimeMs             lastTrainingMs;
    uint32_t                modelAgeSec;
    float                   normalizedMaePct;
    bool                    ready;
    ModelInvalidationReason invalidationReason;
};

}  // namespace prediction
}  // namespace tankview

#endif  // TANKVIEW_MODEL_TYPES_H
