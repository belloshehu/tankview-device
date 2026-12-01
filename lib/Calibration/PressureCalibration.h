#ifndef TANKVIEW_PRESSURE_CALIBRATION_H
#define TANKVIEW_PRESSURE_CALIBRATION_H

#include <stddef.h>
#include <stdint.h>

#include "app_config.h"
#include "board_config.h"
#include "optional_value.h"

namespace tankview {
namespace calibration {

enum class PressureCalibrationError : uint8_t {
    NONE = 0,
    UNCALIBRATED,
    ZERO_SPAN,
    INVALID_REFERENCE_PRESSURE,
    INVALID_DIRECTION,
    INVALID_SAFE_RANGE,
    INVALID_PHYSICS_CONSTANTS,
    INVALID_DEPTH_TABLE
};

struct PressureDepthPoint {
    float pressurePa;
    float depthMeters;
};

struct PressureCalibrationData {
    // Two-point raw ADC -> Pascals calibration (NEVER hardcoded in driver)
    bool     calibrated;
    int32_t  zeroPressureRaw;
    int32_t  referencePressureRaw;
    float    referencePressurePa;
    uint32_t calibrationTimestampMs;
    bool     invertedDirection;  // true if raw ADC decreases as pressure increases

    // Safe operating range (MPS20N0040D provisional 0-40 kPa, configurable)
    float    minSafePressurePa;
    float    maxSafePressurePa;

    // Hydrostatic physics: h = P / (rho * g) + installationOffsetMeters
    float    waterDensityKgM3;          // default 1000.0 kg/m^3
    float    gravityMs2;                // default 9.80665 m/s^2
    float    installationOffsetMeters;  // installation mounting height offset

    // Optional direct installation depth calibration table (compensates nonlinear trapped-air tubes)
    bool               useDepthTable;
    size_t             depthPointCount;
    PressureDepthPoint depthPoints[app_config::PRESSURE_MAX_DEPTH_CAL_POINTS];

    static PressureCalibrationData createUncalibrated();
    static PressureCalibrationData createTwoPoint(int32_t zeroRaw, int32_t refRaw,
                                                  float refPressurePa, uint32_t timestampMs,
                                                  bool inverted = false);

    PressureCalibrationError validate() const;
    bool isValid() const { return validate() == PressureCalibrationError::NONE; }

    OptionalFloat rawToPressurePa(float rawAdc) const;
    bool isPressureInSafeRange(float pressurePa) const;
    OptionalFloat pressureToDepthMeters(float pressurePa) const;
};

}  // namespace calibration
}  // namespace tankview

#endif  // TANKVIEW_PRESSURE_CALIBRATION_H
