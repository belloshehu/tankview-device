#ifndef TANKVIEW_IWATER_LEVEL_SENSOR_H
#define TANKVIEW_IWATER_LEVEL_SENSOR_H

#include <stdint.h>

#include "HalTypes.h"
#include "SensorHealth.h"
#include "SensorMeasurement.h"
#include "SensorTypes.h"
#include "TankModel.h"

namespace tankview {
namespace sensors {

// Common non-blocking contract for all TankView 2.0 water-level sensors.
// Supports continuous, discrete, and binary-threshold sensors without forcing
// every technology to fabricate a continuous percentage.
class IWaterLevelSensor {
public:
    virtual ~IWaterLevelSensor() = default;

    virtual bool init() = 0;
    virtual bool poll(hal::TimeMs nowMs) = 0;

    virtual bool isAvailable() const = 0;
    virtual uint8_t getSensorId() const = 0;
    virtual SensorType getSensorType() const = 0;
    virtual SensorHealthState getHealth() const = 0;
    virtual const SensorHealthMetrics& getHealthMetrics() const = 0;
    virtual CalibrationStatus getCalibrationStatus() const = 0;
    virtual bool isCalibrationValid() const = 0;

    virtual const SensorMeasurement& getLastMeasurement() const = 0;
    virtual hal::TimeMs getLastSuccessTimestampMs() const = 0;
    virtual SensorFaultCode getLastFault() const = 0;
    virtual void getDiagnostics(SensorDiagnostics& outDiag, hal::TimeMs nowMs) const = 0;

    // Allows SensorManager to attach tank geometry for depth/volume normalization
    // and to propagate health thresholds or discrepancy status.
    virtual void setTankModel(const tank::TankModel* tankModel) = 0;
    virtual void setHealthThresholds(const SensorHealthThresholds& thresholds) = 0;
    virtual void setDiscrepancyActive(bool active, hal::TimeMs nowMs) = 0;
    virtual bool evaluateFreshness(hal::TimeMs nowMs) = 0;
};

}  // namespace sensors
}  // namespace tankview

#endif  // TANKVIEW_IWATER_LEVEL_SENSOR_H
