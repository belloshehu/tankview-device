#ifndef TANKVIEW_RESISTIVE_REED_SENSOR_H
#define TANKVIEW_RESISTIVE_REED_SENSOR_H

#include <stdint.h>

#include "HalInterfaces.h"
#include "ReedCalibration.h"
#include "SensorConfiguration.h"
#include "SensorHealth.h"
#include "SignalFilters.h"
#include "interfaces/IWaterLevelSensor.h"

namespace tankview {
namespace sensors {

// Discrete multi-step resistive reed switch ladder driver (ADC1 GPIO36, 3.3 kOhm pull-up).
// Guarantees:
//  - Uses calibrated ADC millivolts (not raw linear assumption).
//  - Supports arbitrary bounded step tables with increasing OR decreasing resistance.
//  - Exposes DISCRETE step interval [minPossibleLevelPct, maxPossibleLevelPct].
//  - Never falsely flags open/short circuit if indistinguishable from a calibrated endpoint.
//  - When uncalibrated, exposes raw ADC, mV, and resistance with CALIBRATION_REQUIRED.
class ResistiveReedSensor : public IWaterLevelSensor {
public:
    ResistiveReedSensor(uint8_t sensorId, hal::IAdc& adc, const hal::IClock& clock,
                        MeasurementSource sourceTag = MeasurementSource::MEASURED);

    bool configure(const ResistiveReedConfig& config);
    bool setCalibration(const calibration::ReedCalibrationTable& table);
    const ResistiveReedConfig& getConfig() const { return config_; }

    bool init() override;
    bool poll(hal::TimeMs nowMs) override;

    bool isAvailable() const override;
    uint8_t getSensorId() const override { return sensorId_; }
    SensorType getSensorType() const override { return SensorType::RESISTIVE_REED; }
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
    void recordInvalidSample(hal::TimeMs nowMs, SensorFaultCode fault, bool isCommError,
                             OptionalInt32 rawAdc, OptionalFloat mv, OptionalFloat resistance);

    uint8_t                          sensorId_;
    hal::IAdc&                       adc_;
    const hal::IClock&               clock_;
    MeasurementSource                sourceTag_;
    ResistiveReedConfig              config_;
    const tank::TankModel*           tankModel_;
    SensorHealthTracker              health_;
    CalibrationStatus                calibrationStatus_;
    SensorMeasurement                lastMeasurement_;

    signal::MedianFilter<float, 9>   medianFilter_;
    signal::MovingAverageFilter<8>   avgFilter_;
    signal::StabilityDetector        stability_;

    bool                             initialized_;
    bool                             hasPolled_;
    hal::TimeMs                      lastSampleMs_;
    int                              confirmedStepIndex_;
    int                              pendingStepIndex_;
    uint8_t                          pendingStepCount_;
    uint8_t                          betweenStepCount_;
    OptionalFloat                    lastFilteredMv_;
};

}  // namespace sensors
}  // namespace tankview

#endif  // TANKVIEW_RESISTIVE_REED_SENSOR_H
