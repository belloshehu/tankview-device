#ifndef TANKVIEW_SENSOR_CONFIGURATION_SERVICE_H
#define TANKVIEW_SENSOR_CONFIGURATION_SERVICE_H

#include <stddef.h>
#include <stdint.h>

#include "IConfigurationStorage.h"
#include "IndicatorController.h"
#include "PersistedConfig.h"
#include "PumpController.h"
#include "SensorManager.h"
#include "SensorTypes.h"

namespace tankview {
namespace config {

enum class ConfigServiceResult : uint8_t {
    OK = 0,
    INVALID_SENSOR_TYPE,
    DUPLICATE_SENSOR,
    INVALID_PUMP_CONFIG,
    PUMP_SHUTDOWN_FAILED,
    SENSOR_INIT_FAILED,
    PERSISTENCE_FAILED,
    CORRUPTION_RESTORED_DEFAULTS
};

struct SensorOptionInfo {
    sensors::SensorType type;
    const char*         displayName;
};

struct StartupLoadReport {
    storage::StorageStatus storageStatus;
    bool                   usedFactoryDefaults;
    bool                   corruptionDetected;
    bool                   sensorInitOk;
    bool                   pumpInitOk;
};

// Centralized sensor & pump configuration service.
// Single gateway shared by GLCD MenuManager (Phase 4) and future Web/BLE/Mobile UIs.
// Executes the transactional 15-step safe sensor switching lifecycle coordinated with
// PumpController and IConfigurationStorage while preserving individual sensor calibrations.
class SensorConfigurationService {
public:
    static constexpr size_t kSupportedOptionCount = 4U;

    SensorConfigurationService(sensors::SensorManager& sensorManager,
                               pump::PumpController& pumpController,
                               storage::IConfigurationStorage& storage,
                               hal::IndicatorController* indicator = nullptr);

    // Boot-time load: restores saved valid config OR applies factory defaults (FLOAT_SWITCH).
    // Never overwrites valid saved configuration on normal startup; flags corruption explicitly.
    StartupLoadReport loadOrApplyFactoryDefaults();

    // User-selectable sensor options (hides unsupported future types).
    static const SensorOptionInfo* getSupportedSensorOptions(size_t& outCount);

    sensors::SensorType getPrimarySensor() const { return current_.sensorConfig.primaryType; }
    sensors::SensorType getSecondarySensor() const { return current_.sensorConfig.secondaryType; }
    uint32_t getConfigRevision() const { return current_.configRevision; }
    bool isInstallationVerified() const { return current_.installationVerified; }
    bool wasCorruptionDetected() const { return corruptionDetected_; }
    const storage::PersistedSystemConfig& getCurrentConfig() const { return current_; }

    // Safe transactional mutations (all preserve per-sensor calibrations & inhibit pump during swap)
    ConfigServiceResult setPrimarySensor(sensors::SensorType newPrimary);
    ConfigServiceResult setSecondarySensor(sensors::SensorType newSecondary);
    ConfigServiceResult setSensorPair(sensors::SensorType newPrimary,
                                      sensors::SensorType newSecondary);
    ConfigServiceResult updateFloatConfig(const sensors::FloatSwitchConfig& floatCfg);
    ConfigServiceResult updateReedCalibration(const calibration::ReedCalibrationTable& cal);
    ConfigServiceResult updatePressureCalibration(const calibration::PressureCalibrationData& cal);
    ConfigServiceResult updateTankConfig(const tank::TankConfiguration& tankCfg);
    ConfigServiceResult updatePumpConfig(const pump::PumpConfiguration& pumpCfg);
    ConfigServiceResult setOperatingModePreference(pump::PumpMode mode);
    ConfigServiceResult setInstallationVerified(bool verified);

    // Restores FLOAT_SWITCH factory defaults, wipes stored overrides, keeps pump safe OFF.
    ConfigServiceResult factoryReset();

    uint32_t getConfigChangeEventCount() const { return configChangeEvents_; }
    ConfigServiceResult getLastResult() const { return lastResult_; }

private:
    ConfigServiceResult applyTransactionalUpdate(const storage::PersistedSystemConfig& candidate,
                                                 bool requireSensorReinit);
    void syncSensorEnableFlags(sensors::SensorSystemConfiguration& sc) const;

    sensors::SensorManager&        sensorManager_;
    pump::PumpController&          pumpController_;
    storage::IConfigurationStorage& storage_;
    hal::IndicatorController*      indicator_;

    storage::PersistedSystemConfig current_;
    bool                           corruptionDetected_;
    uint32_t                       configChangeEvents_;
    ConfigServiceResult            lastResult_;
};

}  // namespace config
}  // namespace tankview

#endif  // TANKVIEW_SENSOR_CONFIGURATION_SERVICE_H
