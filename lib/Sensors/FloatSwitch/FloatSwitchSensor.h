#ifndef TANKVIEW_FLOAT_SWITCH_SENSOR_H
#define TANKVIEW_FLOAT_SWITCH_SENSOR_H

#include <stdint.h>

#include "HalInterfaces.h"
#include "SensorConfiguration.h"
#include "SensorHealth.h"
#include "interfaces/IWaterLevelSensor.h"

namespace tankview {
namespace sensors {

// Binary threshold float switch driver (GPIO39 on TankView V2 — requires external pull resistor).
// NOTE:
//  - Produces BINARY_THRESHOLD bounded level intervals (never invents 0% or 100%).
//  - An open switch and a disconnected cable are electrically indistinguishable.
//  - A software-monitored float switch is NOT independent hardware overflow protection.
class FloatSwitchSensor : public IWaterLevelSensor {
public:
    FloatSwitchSensor(uint8_t sensorId, hal::IGpio& gpio, const hal::IClock& clock,
                      MeasurementSource sourceTag = MeasurementSource::MEASURED);

    bool configure(const FloatSwitchConfig& config);
    const FloatSwitchConfig& getConfig() const { return config_; }

    bool init() override;
    bool poll(hal::TimeMs nowMs) override;

    bool isAvailable() const override;
    uint8_t getSensorId() const override { return sensorId_; }
    SensorType getSensorType() const override { return SensorType::FLOAT_SWITCH; }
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

    bool hasCrossedThreshold() const { return thresholdCrossedThisPoll_; }

private:
    bool validateConfig(const FloatSwitchConfig& cfg) const;
    bool readLogicalActive() const;
    void updateMeasurement(hal::TimeMs nowMs, bool active, bool stable);

    uint8_t                  sensorId_;
    hal::IGpio&              gpio_;
    const hal::IClock&       clock_;
    MeasurementSource        sourceTag_;
    FloatSwitchConfig        config_;
    const tank::TankModel*   tankModel_;
    SensorHealthTracker      health_;
    CalibrationStatus        calibrationStatus_;
    SensorMeasurement        lastMeasurement_;

    bool                     initialized_;
    bool                     rawActive_;
    bool                     debouncedActive_;
    bool                     hasDebouncedState_;
    bool                     thresholdCrossedThisPoll_;
    hal::TimeMs              lastRawChangeMs_;
    hal::TimeMs              chatterWindowStartMs_;
    uint16_t                 transitionsInWindow_;
};

}  // namespace sensors
}  // namespace tankview

#endif  // TANKVIEW_FLOAT_SWITCH_SENSOR_H
