#ifndef TANKVIEW_SENSOR_MANAGER_H
#define TANKVIEW_SENSOR_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#include "HalInterfaces.h"
#include "SensorConfiguration.h"
#include "SensorConsistency.h"
#include "SensorEvents.h"
#include "SensorMeasurement.h"
#include "TankModel.h"
#include "interfaces/IWaterLevelSensor.h"

namespace tankview {
namespace sensors {

struct SensorlessStatus {
    bool              active;
    bool              hasLastValidMeasurement;
    SensorMeasurement lastValidMeasurement;
    hal::TimeMs       lastValidAgeMs;
    SensorFaultCode   unavailableReason;
    bool              predictiveFallbackEvaluated;  // Phase 3: always false (deferred to Phase 7)
};

// Universal Sensor Management orchestrator.
// Guarantees:
//  - Supports all 8 operating configurations (none, single, dual, triple sensors).
//  - Rejects unsupported Phase 3 sensor types explicitly without faking measurements.
//  - Never blindly averages disparate sensor technologies.
//  - Never fabricates continuous percentages from binary float switches or sensorless state.
//  - Never accepts SIMULATED readings as trusted physical output unless allowSimulatedSource=true.
//  - Never directly energizes or controls the pump relay.
class SensorManager {
public:
    explicit SensorManager(const hal::IClock& clock);

    // Attach concrete or mock sensor drivers (caller owns lifetime; zero dynamic allocation).
    void attachSensors(IWaterLevelSensor* pressureSensor,
                       IWaterLevelSensor* reedSensor,
                       IWaterLevelSensor* floatSensor);

    bool configure(const SensorSystemConfiguration& config);
    bool init();

    // Non-blocking periodic acquisition, health evaluation, consistency check & source selection.
    void poll();

    const SensorSystemConfiguration& getConfig() const { return config_; }
    const tank::TankModel& getTankModel() const { return tankModel_; }

    const SensorMeasurement& getActiveMeasurement() const { return activeMeasurement_; }
    SensorSlot getActiveSourceSlot() const { return activeSlot_; }
    SensorType getActiveSourceType() const { return activeMeasurement_.sensorType; }

    const SensorMeasurement* getSlotMeasurement(SensorSlot slot) const;
    IWaterLevelSensor* getSlotSensor(SensorSlot slot) const;

    const ConsistencyReport& getConsistencyReport() const { return consistencyReport_; }
    const SensorlessStatus& getSensorlessStatus() const { return sensorless_; }

    bool hasEvents() const { return !eventQueue_.empty(); }
    bool popEvent(SensorEvent& outEvent) { return eventQueue_.pop(outEvent); }
    void clearEvents() { eventQueue_.clear(); }
    const SensorEventQueue& getEventQueue() const { return eventQueue_; }

    bool isSensorless() const { return sensorless_.active; }
    size_t getConfiguredSlotCount() const;

private:
    IWaterLevelSensor* resolveDriverForType(SensorType type) const;
    bool isSlotUsableAsSource(const IWaterLevelSensor* sensor, const SensorMeasurement& m) const;
    void pollSlot(SensorSlot slot, IWaterLevelSensor* sensor, SensorHealthState& prevHealth,
                  hal::TimeMs nowMs);
    void selectActiveSource(hal::TimeMs nowMs);
    void emitEvent(SensorEventType type, uint8_t sensorId, SensorType sensorType,
                   SensorSlot slot, SensorHealthState health, SensorFaultCode fault,
                   hal::TimeMs nowMs, float value = 0.0f);

    const hal::IClock&         clock_;
    SensorSystemConfiguration  config_;
    tank::TankModel            tankModel_;
    SensorConsistencyEvaluator consistency_;
    SensorEventQueue           eventQueue_;

    // Attached hardware/mock drivers
    IWaterLevelSensor*         pressureDriver_;
    IWaterLevelSensor*         reedDriver_;
    IWaterLevelSensor*         floatDriver_;

    // Active configured slots
    IWaterLevelSensor*         primarySensor_;
    IWaterLevelSensor*         secondarySensor_;
    IWaterLevelSensor*         thresholdSensor_;

    SensorHealthState          prevPrimaryHealth_;
    SensorHealthState          prevSecondaryHealth_;
    SensorHealthState          prevThresholdHealth_;
    bool                       prevDiscrepancyConfirmed_;
    bool                       prevSensorless_;

    SensorSlot                 activeSlot_;
    SensorMeasurement          activeMeasurement_;
    ConsistencyReport          consistencyReport_;
    SensorlessStatus           sensorless_;
    bool                       initialized_;
};

}  // namespace sensors
}  // namespace tankview

#endif  // TANKVIEW_SENSOR_MANAGER_H
