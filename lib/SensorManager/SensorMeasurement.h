#ifndef TANKVIEW_SENSOR_MEASUREMENT_H
#define TANKVIEW_SENSOR_MEASUREMENT_H

#include <stdint.h>

#include "HalTypes.h"
#include "SensorTypes.h"
#include "optional_value.h"

namespace tankview {
namespace sensors {

// Unified water-level measurement data model.
// Unavailable fields are explicitly represented via OptionalValue<T> (.valid == false);
// zero is NEVER used to denote a missing/disconnected measurement.
struct SensorMeasurement {
    uint8_t             sensorId;
    SensorType          sensorType;
    MeasurementCategory category;
    MeasurementSource   source;

    // Raw & intermediate electrical/physical measurements
    OptionalInt32       rawAdc;
    OptionalFloat       rawVoltageMv;
    OptionalFloat       resistanceOhms;
    OptionalFloat       pressurePa;

    // Normalized tank measurements
    OptionalFloat       waterDepthMeters;
    OptionalFloat       waterLevelPct;         // Continuous or discrete nominal level %
    OptionalFloat       waterVolumeLiters;     // Requires valid TankModel
    OptionalFloat       minPossibleLevelPct;   // Lower bound for discrete/binary/uncertain readings
    OptionalFloat       maxPossibleLevelPct;   // Upper bound for discrete/binary/uncertain readings
    OptionalFloat       uncertaintyPct;        // +/- uncertainty estimate (%)

    // Discrete & binary threshold metadata
    OptionalUint8       discreteStepId;
    OptionalBool        thresholdReached;      // True when binary threshold condition is active
    OptionalFloat       thresholdLevelPct;     // Configured installation level of binary switch

    // Timing, quality & health
    hal::TimeMs         timestampMs;
    hal::TimeMs         ageMs;
    bool                measurementValid;
    bool                isStable;
    CalibrationStatus   calibrationStatus;
    SensorHealthState   health;
    SensorFaultCode     faultCode;
    bool                faultConfirmed;        // Distinguishes confirmed vs. suspected faults

    static SensorMeasurement createUnknown(uint8_t id = 0U, SensorType type = SensorType::NONE) {
        SensorMeasurement m{};
        m.sensorId            = id;
        m.sensorType          = type;
        m.category            = MeasurementCategory::UNKNOWN;
        m.source              = MeasurementSource::UNKNOWN;
        m.rawAdc              = OptionalInt32::none();
        m.rawVoltageMv        = OptionalFloat::none();
        m.resistanceOhms      = OptionalFloat::none();
        m.pressurePa          = OptionalFloat::none();
        m.waterDepthMeters    = OptionalFloat::none();
        m.waterLevelPct       = OptionalFloat::none();
        m.waterVolumeLiters   = OptionalFloat::none();
        m.minPossibleLevelPct = OptionalFloat::none();
        m.maxPossibleLevelPct = OptionalFloat::none();
        m.uncertaintyPct      = OptionalFloat::none();
        m.discreteStepId      = OptionalUint8::none();
        m.thresholdReached    = OptionalBool::none();
        m.thresholdLevelPct   = OptionalFloat::none();
        m.timestampMs         = 0U;
        m.ageMs               = 0U;
        m.measurementValid    = false;
        m.isStable            = false;
        m.calibrationStatus   = CalibrationStatus::UNCONFIGURED;
        m.health              = SensorHealthState::UNCONFIGURED;
        m.faultCode           = SensorFaultCode::NOT_CONFIGURED;
        m.faultConfirmed      = false;
        return m;
    }
};

struct SensorDiagnostics {
    uint8_t           sensorId;
    SensorType        sensorType;
    bool              enabled;
    bool              initialized;
    CalibrationStatus calibrationStatus;
    SensorHealthState health;
    SensorFaultCode   activeFault;
    bool              faultConfirmed;
    MeasurementSource source;
    uint32_t          sampleCount;
    uint32_t          errorCount;
    hal::TimeMs       lastSuccessMs;
    hal::TimeMs       measurementAgeMs;
    OptionalInt32     lastRawAdc;
    OptionalFloat     lastFilteredValue;
    OptionalFloat     lastNormalizedLevelPct;
};

}  // namespace sensors
}  // namespace tankview

#endif  // TANKVIEW_SENSOR_MEASUREMENT_H
