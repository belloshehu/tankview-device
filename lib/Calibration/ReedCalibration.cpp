#include "ReedCalibration.h"

#include <math.h>
#include <string.h>

namespace tankview {
namespace calibration {

ReedCalibrationTable ReedCalibrationTable::createEmpty() {
    ReedCalibrationTable table{};
    table.supplyVoltageMv      = board_config::REED_VCC_MV_DEFAULT;
    table.pullupResistanceOhms = board_config::REED_PULLUP_OHMS;
    table.adcLowSaturationMv   = 25.0f;
    table.adcHighSaturationMv  = 3150.0f;
    table.stepCount            = 0U;
    memset(table.steps, 0, sizeof(table.steps));
    return table;
}

float ReedCalibrationTable::expectedVoltageFromResistance(float vccMv, float pullupOhms,
                                                          float sensorResistanceOhms) {
    if (!isfinite(vccMv) || !isfinite(pullupOhms) || !isfinite(sensorResistanceOhms) ||
        vccMv <= 0.0f || pullupOhms <= 0.0f || sensorResistanceOhms < 0.0f) {
        return 0.0f;
    }
    const float denom = pullupOhms + sensorResistanceOhms;
    if (denom <= 0.0f) {
        return 0.0f;
    }
    return vccMv * (sensorResistanceOhms / denom);
}

OptionalFloat ReedCalibrationTable::resistanceFromVoltage(float vccMv, float pullupOhms,
                                                          float adcMv, float highSatMarginMv) {
    if (!isfinite(vccMv) || !isfinite(pullupOhms) || !isfinite(adcMv) || vccMv <= 0.0f ||
        pullupOhms <= 0.0f || adcMv < 0.0f) {
        return OptionalFloat::none();
    }
    const float denom = vccMv - adcMv;
    if (denom <= highSatMarginMv) {
        // Near or at Vcc -> open circuit / saturation, cannot compute finite resistance safely.
        return OptionalFloat::none();
    }
    const float r = pullupOhms * (adcMv / denom);
    if (!isfinite(r) || r < 0.0f) {
        return OptionalFloat::none();
    }
    return OptionalFloat::some(r);
}

ReedCalibrationError ReedCalibrationTable::validate() const {
    if (!isfinite(supplyVoltageMv) || supplyVoltageMv <= 100.0f ||
        !isfinite(pullupResistanceOhms) || pullupResistanceOhms <= 0.0f ||
        !isfinite(adcLowSaturationMv) || !isfinite(adcHighSaturationMv) ||
        adcLowSaturationMv < 0.0f || adcHighSaturationMv <= adcLowSaturationMv ||
        adcHighSaturationMv > supplyVoltageMv + 1.0f) {
        return ReedCalibrationError::INVALID_DIVIDER_PARAMS;
    }

    if (stepCount < 2U) {
        return ReedCalibrationError::TOO_FEW_STEPS;
    }
    if (stepCount > app_config::REED_MAX_CALIBRATION_STEPS) {
        return ReedCalibrationError::TOO_MANY_STEPS;
    }

    // Validate each individual step
    for (size_t i = 0U; i < stepCount; ++i) {
        const ReedStepEntry& s = steps[i];
        if (!isfinite(s.minVoltageMv) || !isfinite(s.maxVoltageMv) ||
            !isfinite(s.expectedVoltageMv) || !isfinite(s.nominalResistanceOhms) ||
            s.nominalResistanceOhms < 0.0f || s.minVoltageMv >= s.maxVoltageMv ||
            s.expectedVoltageMv < s.minVoltageMv || s.expectedVoltageMv > s.maxVoltageMv) {
            return ReedCalibrationError::INVALID_VOLTAGE_RANGE;
        }
        if (s.minVoltageMv < 0.0f || s.maxVoltageMv > supplyVoltageMv) {
            return ReedCalibrationError::UNREACHABLE_VOLTAGE;
        }
        if (!isfinite(s.levelPercent) || s.levelPercent < 0.0f || s.levelPercent > 100.0f ||
            !isfinite(s.minLevelPercent) || !isfinite(s.maxLevelPercent) ||
            s.minLevelPercent < 0.0f || s.maxLevelPercent > 100.0f ||
            s.minLevelPercent > s.levelPercent || s.levelPercent > s.maxLevelPercent) {
            return ReedCalibrationError::INVALID_LEVEL_PERCENT;
        }
    }

    // Check pairwise non-overlap and monotonic voltage-to-level ordering
    // (supports BOTH increasing resistance/voltage and decreasing resistance/voltage with level!)
    int8_t voltageDirection = 0;  // +1 if voltage increases with level, -1 if voltage decreases
    for (size_t i = 0U; i < stepCount; ++i) {
        for (size_t j = i + 1U; j < stepCount; ++j) {
            const ReedStepEntry& a = steps[i];
            const ReedStepEntry& b = steps[j];

            // Overlapping voltage acceptance windows are invalid
            const bool overlaps = (a.minVoltageMv <= b.maxVoltageMv) &&
                                  (b.minVoltageMv <= a.maxVoltageMv);
            if (overlaps) {
                return ReedCalibrationError::OVERLAPPING_RANGES;
            }

            // Levels must be distinct across steps
            if (fabsf(a.levelPercent - b.levelPercent) < 0.001f) {
                return ReedCalibrationError::INCONSISTENT_ORDERING;
            }

            const int8_t lvlSign  = (b.levelPercent > a.levelPercent) ? 1 : -1;
            const int8_t voltSign = (b.expectedVoltageMv > a.expectedVoltageMv) ? 1 : -1;
            const int8_t relDir   = static_cast<int8_t>(lvlSign * voltSign);

            if (voltageDirection == 0) {
                voltageDirection = relDir;
            } else if (relDir != voltageDirection) {
                return ReedCalibrationError::INCONSISTENT_ORDERING;
            }
        }
    }

    return ReedCalibrationError::NONE;
}

bool ReedCalibrationTable::isResistanceIncreasingWithLevel() const {
    if (stepCount < 2U) {
        return true;
    }
    const float dLevel = steps[1].levelPercent - steps[0].levelPercent;
    const float dVolt  = steps[1].expectedVoltageMv - steps[0].expectedVoltageMv;
    return (dLevel * dVolt) > 0.0f;
}

bool ReedCalibrationTable::isShortCircuitDistinguishable() const {
    for (size_t i = 0U; i < stepCount; ++i) {
        if (steps[i].minVoltageMv <= adcLowSaturationMv) {
            return false;
        }
    }
    return true;
}

bool ReedCalibrationTable::isOpenCircuitDistinguishable() const {
    for (size_t i = 0U; i < stepCount; ++i) {
        if (steps[i].maxVoltageMv >= adcHighSaturationMv) {
            return false;
        }
    }
    return true;
}

int ReedCalibrationTable::findStepForVoltage(float voltageMv, int currentStepIndex,
                                             float hysteresisMv) const {
    if (!isfinite(voltageMv) || stepCount == 0U) {
        return -1;
    }
    const float hyst = (hysteresisMv < 0.0f) ? 0.0f : hysteresisMv;

    // First, check if voltage still sits inside the current step's hysteresis-expanded band.
    if (currentStepIndex >= 0 && static_cast<size_t>(currentStepIndex) < stepCount) {
        const ReedStepEntry& cur = steps[currentStepIndex];
        if (voltageMv >= (cur.minVoltageMv - hyst) && voltageMv <= (cur.maxVoltageMv + hyst)) {
            // Only keep current step if voltage has not clearly entered a different step's core band.
            bool inAnotherCore = false;
            for (size_t i = 0U; i < stepCount; ++i) {
                if (static_cast<int>(i) == currentStepIndex) {
                    continue;
                }
                if (voltageMv >= steps[i].minVoltageMv && voltageMv <= steps[i].maxVoltageMv) {
                    inAnotherCore = true;
                    break;
                }
            }
            if (!inAnotherCore) {
                return currentStepIndex;
            }
        }
    }

    for (size_t i = 0U; i < stepCount; ++i) {
        if (voltageMv >= steps[i].minVoltageMv && voltageMv <= steps[i].maxVoltageMv) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

}  // namespace calibration
}  // namespace tankview
