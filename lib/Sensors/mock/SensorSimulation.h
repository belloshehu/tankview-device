#ifndef TANKVIEW_SENSOR_SIMULATION_H
#define TANKVIEW_SENSOR_SIMULATION_H

#include <stdint.h>

#include "MockBoardHal.h"
#include "PressureCalibration.h"
#include "ReedCalibration.h"
#include "SensorConfiguration.h"

namespace tankview {
namespace sensors {
namespace sim {

enum class SimulationScenario : uint8_t {
    STABLE_LEVEL = 0,
    NORMAL_FILLING,
    NORMAL_DRAINING,
    NOISY_MEASUREMENTS,
    REED_INCREASING_RESISTANCE,
    REED_DECREASING_RESISTANCE,
    FLOAT_THRESHOLD_CROSSING,
    PRESSURE_COMM_FAILURE,
    PRESSURE_SATURATION,
    SENSOR_DISCONNECTION_AND_RECOVERY,
    SENSOR_DISAGREEMENT,
    MISSING_CALIBRATION,
    NO_CONFIGURED_SENSORS,
    PRIMARY_TO_SECONDARY_FAILOVER
};

// Reusable tank & sensor physics simulator driving MockAdc, MockGpio, and MockHx710Bus.
// Produces deterministic test fixtures for Phase 3 tests and future PumpController/PredictionEngine.
class TankSensorSimulator {
public:
    TankSensorSimulator(hal::MockClock& clock, hal::MockGpio& gpio,
                        hal::MockAdc& adc, hal::MockHx710Bus& hx710);

    // Helper calibration table builders for tests & simulation demos
    static calibration::ReedCalibrationTable makeStandard5StepReedTable(
        bool increasingResistance = true);
    static calibration::PressureCalibrationData makeStandardPressureCal(
        int32_t zeroRaw = 100000, int32_t refRaw = 1100000, float refPa = 20000.0f);

    void setTankHeightMeters(float heightM) { tankHeightMeters_ = heightM; }
    void setLevelPercent(float levelPct);
    float getLevelPercent() const { return levelPct_; }

    void setReedTable(const calibration::ReedCalibrationTable& table) { reedTable_ = table; }
    void setPressureCal(const calibration::PressureCalibrationData& cal) { pressureCal_ = cal; }
    void setFloatConfig(const FloatSwitchConfig& cfg) { floatConfig_ = cfg; }

    void setNoiseAmplitude(float pressureNoisePa, float reedNoiseMv);
    void setPressureBiasPct(float biasPct) { pressureBiasPct_ = biasPct; }
    void setPressureDisconnected(bool disconnected);
    void setPressureSaturated(bool saturated, bool high = true);

    // Push current physical state into MockGpio, MockAdc, and MockHx710Bus.
    void applyToHardwareMocks(uint32_t stepIndex = 0U);

    // Advance tank level linearly by deltaPct and advance MockClock by deltaMs.
    void step(hal::TimeMs deltaMs, float deltaLevelPct, uint32_t stepIndex = 0U);

private:
    hal::MockClock&                      clock_;
    hal::MockGpio&                       gpio_;
    hal::MockAdc&                        adc_;
    hal::MockHx710Bus&                   hx710_;

    float                                tankHeightMeters_;
    float                                levelPct_;
    float                                pressureNoisePa_;
    float                                reedNoiseMv_;
    float                                pressureBiasPct_;
    bool                                 pressureDisconnected_;
    bool                                 pressureSaturated_;
    bool                                 pressureSaturatedHigh_;

    calibration::ReedCalibrationTable    reedTable_;
    calibration::PressureCalibrationData pressureCal_;
    FloatSwitchConfig                    floatConfig_;
};

}  // namespace sim
}  // namespace sensors
}  // namespace tankview

#endif  // TANKVIEW_SENSOR_SIMULATION_H
