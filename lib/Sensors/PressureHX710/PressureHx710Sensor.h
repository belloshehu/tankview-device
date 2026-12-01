#ifndef TANKVIEW_PRESSURE_HX710_SENSOR_H
#define TANKVIEW_PRESSURE_HX710_SENSOR_H

#include <stdint.h>

#include "HalInterfaces.h"
#include "PressureCalibration.h"
#include "SensorConfiguration.h"
#include "SensorHealth.h"
#include "SignalFilters.h"
#include "interfaces/IWaterLevelSensor.h"

namespace tankview {
namespace sensors {

// Non-blocking MPS20N0040D / HX710B 24-bit pressure sensor driver.
// Uses dedicated clocked serial interface (DOUT=GPIO34, SCK=GPIO23), completely isolated from I2C.
// Guarantees:
//  - Non-blocking data-ready polling with acquisition timeout detection.
//  - Never hardcodes raw ADC zero/span calibration values.
//  - Never silently clamps out-of-range pressures into valid water levels.
//  - Distinguishes confirmed faults (timeout/saturation/out-of-range) from suspected faults
//    (possible pneumatic leak or slow drift).
//  - Never flags a constant water pressure as a defective sensor.
class PressureHx710Sensor : public IWaterLevelSensor {
public:
    static constexpr int32_t kAdc24Min = -8388608;
    static constexpr int32_t kAdc24Max = 8388607;

    PressureHx710Sensor(uint8_t sensorId, hal::IHx710Bus& bus, const hal::IClock& clock,
                        MeasurementSource sourceTag = MeasurementSource::MEASURED);

    bool configure(const PressureHx710Config& config);
    bool setCalibration(const calibration::PressureCalibrationData& cal);
    const PressureHx710Config& getConfig() const { return config_; }

    bool init() override;
    bool poll(hal::TimeMs nowMs) override;

    bool isAvailable() const override;
    uint8_t getSensorId() const override { return sensorId_; }
    SensorType getSensorType() const override { return SensorType::PRESSURE_HX710; }
    SensorHealthState getHealth() const override { return health_.getState(); }
    const SensorHealthMetrics& getHealthMetrics() const override { return health_.getMetrics(); }
    CalibrationStatus getCalibrationStatus() const override { return calibrationStatus_; }
    bool isCalibrationValid() const override {
        return calibrationStatus_ == CalibrationStatus::CALIBRATED;
    }

    const SensorMeasurement& getLastMeasurement() const override { return lastMeasurement_; }
    hal::TimeMs getLastSuccessTimestampMs() const override {
        return health_.getMetrics().lastSuccessMs;
    }
    SensorFaultCode getLastFault() const override { return health_.getMetrics().lastFault; }
    void getDiagnostics(SensorDiagnostics& outDiag, hal::TimeMs nowMs) const override;

    void setTankModel(const tank::TankModel* tankModel) override { tankModel_ = tankModel; }
    void setHealthThresholds(const SensorHealthThresholds& thresholds) override {
        health_.configure(thresholds);
    }
    void setDiscrepancyActive(bool active, hal::TimeMs nowMs) override;
    bool evaluateFreshness(hal::TimeMs nowMs) override;

private:
    void evaluateCalibrationStatus();
    void recordFailureSample(hal::TimeMs nowMs, SensorFaultCode fault, bool isCommError,
                             OptionalInt32 rawAdc, OptionalFloat pressurePa);

    uint8_t                             sensorId_;
    hal::IHx710Bus&                     bus_;
    const hal::IClock&                  clock_;
    MeasurementSource                   sourceTag_;
    PressureHx710Config                 config_;
    const tank::TankModel*              tankModel_;
    SensorHealthTracker                 health_;
    CalibrationStatus                   calibrationStatus_;
    SensorMeasurement                   lastMeasurement_;

    signal::MedianFilter<int32_t, 9>    rawMedian_;
    signal::EwmaFilter                  pressureEwma_;
    signal::MovingAverageFilter<6>      noiseWindow_;
    signal::StabilityDetector           stability_;

    bool                                initialized_;
    bool                                hasPolled_;
    hal::TimeMs                         lastSampleMs_;
    hal::TimeMs                         lastReadySeenMs_;
    bool                                hasPrevPressure_;
    float                               prevPressurePa_;
    hal::TimeMs                         prevPressureMs_;
    uint16_t                            consecutiveSlowDrops_;
    float                               dropAccumulatedPa_;
    OptionalFloat                       lastFilteredPressurePa_;
};

}  // namespace sensors
}  // namespace tankview

#endif  // TANKVIEW_PRESSURE_HX710_SENSOR_H
