#ifndef TANKVIEW_REED_CALIBRATION_H
#define TANKVIEW_REED_CALIBRATION_H

#include <stddef.h>
#include <stdint.h>

#include "app_config.h"
#include "board_config.h"
#include "optional_value.h"

namespace tankview {
namespace calibration {

enum class ReedCalibrationError : uint8_t {
    NONE = 0,
    TOO_FEW_STEPS,
    TOO_MANY_STEPS,
    INVALID_DIVIDER_PARAMS,
    INVALID_VOLTAGE_RANGE,
    OVERLAPPING_RANGES,
    INCONSISTENT_ORDERING,
    UNREACHABLE_VOLTAGE,
    INVALID_LEVEL_PERCENT
};

struct ReedStepEntry {
    uint8_t       stepId;
    float         nominalResistanceOhms;
    float         expectedVoltageMv;
    float         minVoltageMv;
    float         maxVoltageMv;
    float         levelPercent;
    float         minLevelPercent;
    float         maxLevelPercent;
    OptionalFloat depthMeters;
    OptionalFloat volumeLiters;
};

struct ReedCalibrationTable {
    float         supplyVoltageMv;
    float         pullupResistanceOhms;
    float         adcLowSaturationMv;
    float         adcHighSaturationMv;
    size_t        stepCount;
    ReedStepEntry steps[app_config::REED_MAX_CALIBRATION_STEPS];

    static ReedCalibrationTable createEmpty();

    // Helper for computing expected divider voltage: Vadc = Vcc * R / (Rpullup + R)
    static float expectedVoltageFromResistance(float vccMv, float pullupOhms,
                                               float sensorResistanceOhms);

    // Inverse divider calculation: Rsensor = Rpullup * Vadc / (Vcc - Vadc)
    // Safely rejects division by zero, negative voltage, and saturation.
    static OptionalFloat resistanceFromVoltage(float vccMv, float pullupOhms,
                                               float adcMv, float highSatMarginMv = 15.0f);

    ReedCalibrationError validate() const;
    bool isValid() const { return validate() == ReedCalibrationError::NONE; }

    // True when calibrated steps monotonically increase resistance as water level rises.
    bool isResistanceIncreasingWithLevel() const;

    // Endpoint electrical-fault distinguishability checks:
    // Do NOT flag short/open circuit as a fault if a valid calibrated step overlaps that endpoint!
    bool isShortCircuitDistinguishable() const;
    bool isOpenCircuitDistinguishable() const;

    // Find step matching voltageMv, applying hysteresis around currentStepIndex if >= 0.
    int findStepForVoltage(float voltageMv, int currentStepIndex, float hysteresisMv) const;
};

}  // namespace calibration
}  // namespace tankview

#endif  // TANKVIEW_REED_CALIBRATION_H
