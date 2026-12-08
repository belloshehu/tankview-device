#include "feature_config.h"
#if ENABLE_DEV_SIMULATION

#include "mock/SensorSimulation.h"

#include <math.h>

#include "board_config.h"

namespace tankview {
namespace sensors {
namespace sim {

TankSensorSimulator::TankSensorSimulator(hal::MockClock& clock, hal::MockGpio& gpio,
                                         hal::MockAdc& adc, hal::MockHx710Bus& hx710)
    : clock_(clock),
      gpio_(gpio),
      adc_(adc),
      hx710_(hx710),
      tankHeightMeters_(2.0f),
      levelPct_(50.0f),
      pressureNoisePa_(0.0f),
      reedNoiseMv_(0.0f),
      pressureBiasPct_(0.0f),
      pressureDisconnected_(false),
      pressureSaturated_(false),
      pressureSaturatedHigh_(true),
      reedTable_(makeStandard5StepReedTable(true)),
      pressureCal_(makeStandardPressureCal()),
      floatConfig_(FloatSwitchConfig::createDefaultDisabled()) {
    floatConfig_.enabled           = true;
    floatConfig_.thresholdLevelPct = 90.0f;
}

calibration::ReedCalibrationTable TankSensorSimulator::makeStandard5StepReedTable(
    bool increasingResistance) {
    calibration::ReedCalibrationTable table = calibration::ReedCalibrationTable::createEmpty();
    table.supplyVoltageMv                   = 3300.0f;
    table.pullupResistanceOhms              = 3300.0f;
    table.adcLowSaturationMv                = 50.0f;
    table.adcHighSaturationMv               = 3150.0f;
    table.stepCount                         = 5U;

    // 5 distinct resistance steps yielding well-separated voltages inside [350 mV, 2600 mV]
    static const float kResistancesAsc[5] = {470.0f, 1200.0f, 2700.0f, 5600.0f, 12000.0f};
    static const float kLevels[5]         = {0.0f, 25.0f, 50.0f, 75.0f, 100.0f};
    static const float kMinLevels[5]      = {0.0f, 12.5f, 37.5f, 62.5f, 87.5f};
    static const float kMaxLevels[5]      = {12.5f, 37.5f, 62.5f, 87.5f, 100.0f};

    for (size_t i = 0U; i < 5U; ++i) {
        const size_t rIdx = increasingResistance ? i : (4U - i);
        const float r     = kResistancesAsc[rIdx];
        const float vExp  = calibration::ReedCalibrationTable::expectedVoltageFromResistance(
            table.supplyVoltageMv, table.pullupResistanceOhms, r);

        calibration::ReedStepEntry& s = table.steps[i];
        s.stepId                      = static_cast<uint8_t>(i);
        s.nominalResistanceOhms       = r;
        s.expectedVoltageMv           = vExp;
        s.minVoltageMv                = vExp - 110.0f;
        s.maxVoltageMv                = vExp + 110.0f;
        s.levelPercent                = kLevels[i];
        s.minLevelPercent             = kMinLevels[i];
        s.maxLevelPercent             = kMaxLevels[i];
        s.depthMeters                 = OptionalFloat::none();
        s.volumeLiters                = OptionalFloat::none();
    }
    return table;
}

calibration::PressureCalibrationData TankSensorSimulator::makeStandardPressureCal(
    int32_t zeroRaw, int32_t refRaw, float refPa) {
    return calibration::PressureCalibrationData::createTwoPoint(zeroRaw, refRaw, refPa, 1000U,
                                                                false);
}

void TankSensorSimulator::setLevelPercent(float levelPct) {
    if (levelPct < 0.0f) {
        levelPct_ = 0.0f;
    } else if (levelPct > 100.0f) {
        levelPct_ = 100.0f;
    } else {
        levelPct_ = levelPct;
    }
}

void TankSensorSimulator::setNoiseAmplitude(float pressureNoisePa, float reedNoiseMv) {
    pressureNoisePa_ = pressureNoisePa;
    reedNoiseMv_     = reedNoiseMv;
}

void TankSensorSimulator::setPressureDisconnected(bool disconnected) {
    pressureDisconnected_ = disconnected;
    if (disconnected) {
        hx710_.setDataReady(false);
    } else {
        hx710_.setDataReady(true);
        hx710_.setError(hal::HalStatus::OK);
    }
}

void TankSensorSimulator::setPressureSaturated(bool saturated, bool high) {
    pressureSaturated_     = saturated;
    pressureSaturatedHigh_ = high;
}

void TankSensorSimulator::applyToHardwareMocks(uint32_t stepIndex) {
    const float noiseSign = ((stepIndex & 1U) == 0U) ? 1.0f : -1.0f;

    // 1. Update Float Switch GPIO39
    const bool aboveOrEq = (levelPct_ >= floatConfig_.thresholdLevelPct);
    const bool logicalActive = floatConfig_.detectsAtOrAbove ? aboveOrEq : !aboveOrEq;
    const bool electricallyAsserted = floatConfig_.normallyOpen ? logicalActive : !logicalActive;
    const bool pinLevel = floatConfig_.activeHigh ? electricallyAsserted : !electricallyAsserted;
    gpio_.setInputLevel(floatConfig_.pin, pinLevel);

    // 2. Update Resistive Reed ADC1 GPIO36 based on nearest calibrated step
    if (reedTable_.stepCount > 0U) {
        size_t bestIdx   = 0U;
        float  bestDelta = fabsf(levelPct_ - reedTable_.steps[0].levelPercent);
        for (size_t i = 1U; i < reedTable_.stepCount; ++i) {
            const float d = fabsf(levelPct_ - reedTable_.steps[i].levelPercent);
            if (d < bestDelta) {
                bestDelta = d;
                bestIdx   = i;
            }
        }
        const float mv = reedTable_.steps[bestIdx].expectedVoltageMv + (noiseSign * reedNoiseMv_);
        adc_.setChannelVoltageMv(static_cast<uint8_t>(board_config::REED_SENSOR_PIN), mv);
    }

    // 3. Update HX710B Pressure Bus (GPIO34/23)
    if (pressureDisconnected_) {
        hx710_.setDataReady(false);
    } else if (pressureSaturated_) {
        hx710_.setDataReady(true);
        hx710_.setRawValue(pressureSaturatedHigh_ ? 8388607 : -8388608);
    } else {
        hx710_.setDataReady(true);
        const float effectivePct = levelPct_ + pressureBiasPct_;
        const float depthM       = (effectivePct / 100.0f) * tankHeightMeters_;
        const float pa = (depthM * pressureCal_.waterDensityKgM3 * pressureCal_.gravityMs2) +
                         (noiseSign * pressureNoisePa_);
        const double span = static_cast<double>(pressureCal_.referencePressureRaw) -
                            static_cast<double>(pressureCal_.zeroPressureRaw);
        const double rawD = static_cast<double>(pressureCal_.zeroPressureRaw) +
                            (static_cast<double>(pa) /
                             static_cast<double>(pressureCal_.referencePressurePa)) *
                                span;
        hx710_.setRawValue(static_cast<int32_t>(rawD));
    }
}

void TankSensorSimulator::step(hal::TimeMs deltaMs, float deltaLevelPct, uint32_t stepIndex) {
    clock_.advanceMs(deltaMs);
    setLevelPercent(levelPct_ + deltaLevelPct);
    applyToHardwareMocks(stepIndex);
}

}  // namespace sim
}  // namespace sensors
}  // namespace tankview

#endif  // ENABLE_DEV_SIMULATION
