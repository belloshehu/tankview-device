#include "PressureCalibration.h"

#include <math.h>
#include <string.h>

namespace tankview {
namespace calibration {

PressureCalibrationData PressureCalibrationData::createUncalibrated() {
    PressureCalibrationData cal{};
    cal.calibrated               = false;
    cal.zeroPressureRaw          = 0;
    cal.referencePressureRaw     = 0;
    cal.referencePressurePa      = 0.0f;
    cal.calibrationTimestampMs   = 0U;
    cal.invertedDirection        = false;
    cal.minSafePressurePa        = board_config::PRESSURE_DEFAULT_MIN_PA;
    cal.maxSafePressurePa        = board_config::PRESSURE_DEFAULT_MAX_PA;
    cal.waterDensityKgM3         = 1000.0f;
    cal.gravityMs2               = 9.80665f;
    cal.installationOffsetMeters = 0.0f;
    cal.useDepthTable            = false;
    cal.depthPointCount          = 0U;
    memset(cal.depthPoints, 0, sizeof(cal.depthPoints));
    return cal;
}

PressureCalibrationData PressureCalibrationData::createTwoPoint(int32_t zeroRaw, int32_t refRaw,
                                                                float refPressurePa,
                                                                uint32_t timestampMs,
                                                                bool inverted) {
    PressureCalibrationData cal = createUncalibrated();
    cal.calibrated              = true;
    cal.zeroPressureRaw         = zeroRaw;
    cal.referencePressureRaw    = refRaw;
    cal.referencePressurePa     = refPressurePa;
    cal.calibrationTimestampMs  = timestampMs;
    cal.invertedDirection       = inverted;
    return cal;
}

PressureCalibrationError PressureCalibrationData::validate() const {
    if (!calibrated) {
        return PressureCalibrationError::UNCALIBRATED;
    }
    const int64_t span = static_cast<int64_t>(referencePressureRaw) -
                         static_cast<int64_t>(zeroPressureRaw);
    if (span == 0) {
        return PressureCalibrationError::ZERO_SPAN;
    }
    if (!isfinite(referencePressurePa) || referencePressurePa <= 0.0f) {
        return PressureCalibrationError::INVALID_REFERENCE_PRESSURE;
    }
    if ((!invertedDirection && span < 0) || (invertedDirection && span > 0)) {
        return PressureCalibrationError::INVALID_DIRECTION;
    }
    if (!isfinite(minSafePressurePa) || !isfinite(maxSafePressurePa) ||
        maxSafePressurePa <= minSafePressurePa) {
        return PressureCalibrationError::INVALID_SAFE_RANGE;
    }
    if (!isfinite(waterDensityKgM3) || waterDensityKgM3 <= 500.0f || waterDensityKgM3 > 1500.0f ||
        !isfinite(gravityMs2) || gravityMs2 <= 9.0f || gravityMs2 > 10.5f ||
        !isfinite(installationOffsetMeters)) {
        return PressureCalibrationError::INVALID_PHYSICS_CONSTANTS;
    }

    if (useDepthTable) {
        if (depthPointCount < 2U || depthPointCount > app_config::PRESSURE_MAX_DEPTH_CAL_POINTS) {
            return PressureCalibrationError::INVALID_DEPTH_TABLE;
        }
        for (size_t i = 0U; i < depthPointCount; ++i) {
            const PressureDepthPoint& pt = depthPoints[i];
            if (!isfinite(pt.pressurePa) || !isfinite(pt.depthMeters) || pt.depthMeters < 0.0f) {
                return PressureCalibrationError::INVALID_DEPTH_TABLE;
            }
            if (i > 0U) {
                const PressureDepthPoint& prev = depthPoints[i - 1U];
                if (pt.pressurePa <= prev.pressurePa || pt.depthMeters < prev.depthMeters) {
                    return PressureCalibrationError::INVALID_DEPTH_TABLE;
                }
            }
        }
    }

    return PressureCalibrationError::NONE;
}

OptionalFloat PressureCalibrationData::rawToPressurePa(float rawAdc) const {
    if (!isValid() || !isfinite(rawAdc)) {
        return OptionalFloat::none();
    }
    const double span = static_cast<double>(referencePressureRaw) -
                        static_cast<double>(zeroPressureRaw);
    if (span == 0.0) {
        return OptionalFloat::none();
    }
    const double delta = static_cast<double>(rawAdc) - static_cast<double>(zeroPressureRaw);
    const double pa    = (delta / span) * static_cast<double>(referencePressurePa);
    if (!isfinite(pa)) {
        return OptionalFloat::none();
    }
    return OptionalFloat::some(static_cast<float>(pa));
}

bool PressureCalibrationData::isPressureInSafeRange(float pressurePa) const {
    if (!isfinite(pressurePa)) {
        return false;
    }
    return (pressurePa >= minSafePressurePa) && (pressurePa <= maxSafePressurePa);
}

OptionalFloat PressureCalibrationData::pressureToDepthMeters(float pressurePa) const {
    if (!isValid() || !isfinite(pressurePa)) {
        return OptionalFloat::none();
    }
    // Do NOT silently clamp out-of-range pressures into valid water depth.
    if (!isPressureInSafeRange(pressurePa)) {
        return OptionalFloat::none();
    }

    if (useDepthTable && depthPointCount >= 2U) {
        if (pressurePa <= depthPoints[0].pressurePa) {
            const float h = depthPoints[0].depthMeters + installationOffsetMeters;
            return OptionalFloat::some(h < 0.0f ? 0.0f : h);
        }
        const size_t last = depthPointCount - 1U;
        if (pressurePa >= depthPoints[last].pressurePa) {
            const float h = depthPoints[last].depthMeters + installationOffsetMeters;
            return OptionalFloat::some(h < 0.0f ? 0.0f : h);
        }
        for (size_t i = 1U; i < depthPointCount; ++i) {
            const PressureDepthPoint& a = depthPoints[i - 1U];
            const PressureDepthPoint& b = depthPoints[i];
            if (pressurePa <= b.pressurePa) {
                const float frac = (pressurePa - a.pressurePa) / (b.pressurePa - a.pressurePa);
                const float h    = a.depthMeters + frac * (b.depthMeters - a.depthMeters) +
                                installationOffsetMeters;
                return OptionalFloat::some(h < 0.0f ? 0.0f : h);
            }
        }
    }

    // Standard hydrostatic relation: h = P / (rho * g) + offset
    const float h = (pressurePa / (waterDensityKgM3 * gravityMs2)) + installationOffsetMeters;
    return OptionalFloat::some(h < 0.0f ? 0.0f : h);
}

}  // namespace calibration
}  // namespace tankview
