#include "SensorConfigurationService.h"

namespace tankview {
namespace config {

namespace {
const SensorOptionInfo kSupportedOptions[SensorConfigurationService::kSupportedOptionCount] = {
    {sensors::SensorType::FLOAT_SWITCH, "Float switch"},
    {sensors::SensorType::RESISTIVE_REED, "Reed switch"},
    {sensors::SensorType::PRESSURE_HX710, "Pressure sensor"},
    {sensors::SensorType::NONE, "No sensor"}};
}  // namespace

SensorConfigurationService::SensorConfigurationService(sensors::SensorManager& sensorManager,
                                                       pump::PumpController& pumpController,
                                                       storage::IConfigurationStorage& storage,
                                                       hal::IndicatorController* indicator)
    : sensorManager_(sensorManager),
      pumpController_(pumpController),
      storage_(storage),
      indicator_(indicator),
      current_(storage::PersistedSystemConfig::createFactoryDefault()),
      corruptionDetected_(false),
      configChangeEvents_(0U),
      lastResult_(ConfigServiceResult::OK) {}

const SensorOptionInfo* SensorConfigurationService::getSupportedSensorOptions(size_t& outCount) {
    outCount = kSupportedOptionCount;
    return kSupportedOptions;
}

void SensorConfigurationService::syncSensorEnableFlags(
    sensors::SensorSystemConfiguration& sc) const {
    auto isSelected = [&sc](sensors::SensorType t) {
        return sc.primaryType == t || sc.secondaryType == t || sc.thresholdType == t;
    };
    sc.floatConfig.enabled    = isSelected(sensors::SensorType::FLOAT_SWITCH);
    sc.reedConfig.enabled     = isSelected(sensors::SensorType::RESISTIVE_REED);
    sc.pressureConfig.enabled = isSelected(sensors::SensorType::PRESSURE_HX710);

    // If float switch is paired alongside pressure or reed, treat as supplementary unless fixed.
    if (sc.floatConfig.enabled && sc.primaryType != sensors::SensorType::FLOAT_SWITCH) {
        sc.floatConfig.role = sensors::FloatSwitchRole::HIGH_LEVEL;
        if (sc.floatConfig.controlMode == sensors::FloatControlMode::CABLE_HYSTERESIS) {
            sc.floatConfig.controlMode = sensors::FloatControlMode::SUPPLEMENTARY;
        }
    } else if (sc.primaryType == sensors::SensorType::FLOAT_SWITCH) {
        sc.floatConfig.role = sensors::FloatSwitchRole::PRIMARY_THRESHOLD;
    }
}

StartupLoadReport SensorConfigurationService::loadOrApplyFactoryDefaults() {
    StartupLoadReport report{storage::StorageStatus::NOT_INITIALIZED, false, false, false, false};

    const storage::StorageStatus initSt = storage_.init();
    if (initSt != storage::StorageStatus::OK) {
        report.storageStatus      = initSt;
        report.usedFactoryDefaults = true;
        current_                  = storage::PersistedSystemConfig::createFactoryDefault();
    } else {
        storage::PersistedSystemConfig loaded{};
        const storage::StorageStatus loadSt = storage_.load(loaded);
        report.storageStatus                = loadSt;

        if (loadSt == storage::StorageStatus::OK) {
            // Validate loaded sensor types and pump config before applying.
            const bool typesOk =
                sensors::isUserSelectableSensor(loaded.sensorConfig.primaryType) &&
                sensors::isUserSelectableSensor(loaded.sensorConfig.secondaryType) &&
                (loaded.sensorConfig.primaryType == sensors::SensorType::NONE ||
                 loaded.sensorConfig.primaryType != loaded.sensorConfig.secondaryType);
            const calibration::ReedCalibrationTable* rCal =
                (loaded.sensorConfig.primaryType == sensors::SensorType::RESISTIVE_REED)
                    ? &loaded.sensorConfig.reedConfig.calibration
                    : nullptr;
            const bool pumpOk =
                (loaded.pumpConfig.validateForSensor(loaded.sensorConfig.primaryType,
                                                     loaded.sensorConfig.floatConfig,
                                                     rCal) == pump::PumpConfigError::NONE);
            if (typesOk && pumpOk) {
                current_            = loaded;
                corruptionDetected_ = false;
            } else {
                // Semantically corrupted config -> restore safe factory defaults & require verify.
                current_                   = storage::PersistedSystemConfig::createFactoryDefault();
                corruptionDetected_        = true;
                report.corruptionDetected  = true;
                report.usedFactoryDefaults = true;
            }
        } else if (loadSt == storage::StorageStatus::NOT_FOUND) {
            // First boot: apply factory default (FLOAT_SWITCH) without clobbering existing data.
            current_                   = storage::PersistedSystemConfig::createFactoryDefault();
            corruptionDetected_        = false;
            report.usedFactoryDefaults = true;
        } else {
            // CRC corruption or unsupported version: report fault & restore safe factory defaults.
            current_                   = storage::PersistedSystemConfig::createFactoryDefault();
            corruptionDetected_        = true;
            report.corruptionDetected  = true;
            report.usedFactoryDefaults = true;
        }
    }

    syncSensorEnableFlags(current_.sensorConfig);
    current_.sensorConfig.installationVerified = current_.installationVerified;

    report.sensorInitOk = sensorManager_.configure(current_.sensorConfig) && sensorManager_.init();
    pumpController_.setInstallationVerified(current_.installationVerified);

    // Persisted mode preference is restored safely; relay NEVER energizes immediately on boot.
    const pump::PumpMode bootMode =
        (current_.pumpConfig.powerRestorePolicy == pump::PowerRestorePolicy::STAY_OFF_SAFE)
            ? pump::PumpMode::OFF
            : current_.operatingModePreference;
    report.pumpInitOk =
        pumpController_.init(current_.pumpConfig, bootMode, current_.configRevision);

    if (report.corruptionDetected) {
        lastResult_ = ConfigServiceResult::CORRUPTION_RESTORED_DEFAULTS;
        if (indicator_ != nullptr) {
            indicator_->triggerEventTone(hal::IndicatorPattern::CRITICAL_FAULT);
        }
    } else {
        lastResult_ = ConfigServiceResult::OK;
    }

    return report;
}

ConfigServiceResult SensorConfigurationService::applyTransactionalUpdate(
    const storage::PersistedSystemConfig& candidateIn, bool requireSensorReinit) {
    storage::PersistedSystemConfig candidate = candidateIn;

    // Step 1: Validate requested sensor types & uniqueness.
    if (!sensors::isUserSelectableSensor(candidate.sensorConfig.primaryType) ||
        !sensors::isUserSelectableSensor(candidate.sensorConfig.secondaryType)) {
        lastResult_ = ConfigServiceResult::INVALID_SENSOR_TYPE;
        return lastResult_;
    }
    if (candidate.sensorConfig.primaryType != sensors::SensorType::NONE &&
        candidate.sensorConfig.primaryType == candidate.sensorConfig.secondaryType) {
        lastResult_ = ConfigServiceResult::DUPLICATE_SENSOR;
        return lastResult_;
    }

    syncSensorEnableFlags(candidate.sensorConfig);
    candidate.sensorConfig.installationVerified = candidate.installationVerified;

    // Validate resulting pump configuration against the target primary sensor.
    const calibration::ReedCalibrationTable* reedCal =
        (candidate.sensorConfig.primaryType == sensors::SensorType::RESISTIVE_REED)
            ? &candidate.sensorConfig.reedConfig.calibration
            : nullptr;
    if (candidate.pumpConfig.validateForSensor(candidate.sensorConfig.primaryType,
                                               candidate.sensorConfig.floatConfig,
                                               reedCal) != pump::PumpConfigError::NONE) {
        lastResult_ = ConfigServiceResult::INVALID_PUMP_CONFIG;
        return lastResult_;
    }

    // Steps 2-6: Enter CONFIGURATION_PENDING -> stop active pump, confirm relay OFF, cancel starts.
    if (!pumpController_.enterConfigurationPending("config_update")) {
        lastResult_ = ConfigServiceResult::PUMP_SHUTDOWN_FAILED;
        return lastResult_;
    }

    const storage::PersistedSystemConfig rollbackBackup = current_;
    candidate.configRevision = current_.configRevision + 1U;
    candidate.updateCrc();

    // Steps 7-11: Reconfigure & initialize newly selected sensor(s) while preserving calibrations.
    bool sensorOk = true;
    if (requireSensorReinit) {
        sensorOk = sensorManager_.configure(candidate.sensorConfig) && sensorManager_.init();
        if (sensorOk && candidate.sensorConfig.primaryType != sensors::SensorType::NONE) {
            const sensors::IWaterLevelSensor* pDrv =
                sensorManager_.getSlotSensor(sensors::SensorSlot::PRIMARY);
            if (pDrv == nullptr ||
                pDrv->getHealth() == sensors::SensorHealthState::UNAVAILABLE) {
                sensorOk = false;
            }
        }
    }

    if (!sensorOk) {
        // Restore previous runtime config safely & keep pump inactive.
        sensorManager_.configure(rollbackBackup.sensorConfig);
        sensorManager_.init();
        pumpController_.exitConfigurationPending(rollbackBackup.pumpConfig,
                                                 rollbackBackup.configRevision, true);
        lastResult_ = ConfigServiceResult::SENSOR_INIT_FAILED;
        if (indicator_ != nullptr) {
            indicator_->triggerEventTone(hal::IndicatorPattern::SENSOR_FAILURE);
        }
        return lastResult_;
    }

    // Step 13: Transactional persistence — roll back runtime state if storage fails!
    if (storage_.isInitialized()) {
        const storage::StorageStatus saveSt = storage_.save(candidate);
        if (saveSt != storage::StorageStatus::OK) {
            if (requireSensorReinit) {
                sensorManager_.configure(rollbackBackup.sensorConfig);
                sensorManager_.init();
            }
            pumpController_.exitConfigurationPending(rollbackBackup.pumpConfig,
                                                     rollbackBackup.configRevision, true);
            lastResult_ = ConfigServiceResult::PERSISTENCE_FAILED;
            if (indicator_ != nullptr) {
                indicator_->triggerEventTone(hal::IndicatorPattern::CRITICAL_FAULT);
            }
            return lastResult_;
        }
    }

    // Steps 12, 14, 15: Commit in-memory state, exit CONFIGURATION_PENDING safely (pump stays OFF).
    current_ = candidate;
    pumpController_.setInstallationVerified(current_.installationVerified);
    pumpController_.exitConfigurationPending(current_.pumpConfig, current_.configRevision, true);
    ++configChangeEvents_;
    lastResult_ = ConfigServiceResult::OK;

    if (indicator_ != nullptr) {
        indicator_->triggerEventTone(hal::IndicatorPattern::SENSOR_CONFIG_CHANGED);
    }
    return lastResult_;
}

ConfigServiceResult SensorConfigurationService::setPrimarySensor(sensors::SensorType newPrimary) {
    storage::PersistedSystemConfig cand = current_;
    cand.sensorConfig.primaryType       = newPrimary;
    // Automatically adjust thresholdBasis to fit the newly chosen sensor cleanly.
    if (newPrimary == sensors::SensorType::FLOAT_SWITCH) {
        cand.pumpConfig.thresholdBasis = pump::ThresholdBasis::FLOAT_SWITCH_STATE;
    } else if (newPrimary == sensors::SensorType::RESISTIVE_REED ||
               newPrimary == sensors::SensorType::PRESSURE_HX710) {
        cand.pumpConfig.thresholdBasis = pump::ThresholdBasis::WATER_LEVEL_PERCENT;
    }
    return applyTransactionalUpdate(cand, true);
}

ConfigServiceResult SensorConfigurationService::setSecondarySensor(
    sensors::SensorType newSecondary) {
    storage::PersistedSystemConfig cand = current_;
    cand.sensorConfig.secondaryType     = newSecondary;
    return applyTransactionalUpdate(cand, true);
}

ConfigServiceResult SensorConfigurationService::setSensorPair(sensors::SensorType newPrimary,
                                                              sensors::SensorType newSecondary) {
    storage::PersistedSystemConfig cand = current_;
    cand.sensorConfig.primaryType       = newPrimary;
    cand.sensorConfig.secondaryType     = newSecondary;
    if (newPrimary == sensors::SensorType::FLOAT_SWITCH) {
        cand.pumpConfig.thresholdBasis = pump::ThresholdBasis::FLOAT_SWITCH_STATE;
    } else if (newPrimary == sensors::SensorType::RESISTIVE_REED ||
               newPrimary == sensors::SensorType::PRESSURE_HX710) {
        cand.pumpConfig.thresholdBasis = pump::ThresholdBasis::WATER_LEVEL_PERCENT;
    }
    return applyTransactionalUpdate(cand, true);
}

ConfigServiceResult SensorConfigurationService::updateFloatConfig(
    const sensors::FloatSwitchConfig& floatCfg) {
    storage::PersistedSystemConfig cand = current_;
    cand.sensorConfig.floatConfig       = floatCfg;
    return applyTransactionalUpdate(cand, true);
}

ConfigServiceResult SensorConfigurationService::updateReedCalibration(
    const calibration::ReedCalibrationTable& cal) {
    storage::PersistedSystemConfig cand    = current_;
    cand.sensorConfig.reedConfig.calibration = cal;
    return applyTransactionalUpdate(cand, true);
}

ConfigServiceResult SensorConfigurationService::updatePressureCalibration(
    const calibration::PressureCalibrationData& cal) {
    storage::PersistedSystemConfig cand          = current_;
    cand.sensorConfig.pressureConfig.calibration = cal;
    return applyTransactionalUpdate(cand, true);
}

ConfigServiceResult SensorConfigurationService::updateTankConfig(
    const tank::TankConfiguration& tankCfg) {
    storage::PersistedSystemConfig cand = current_;
    cand.sensorConfig.tankConfig        = tankCfg;
    return applyTransactionalUpdate(cand, true);
}

ConfigServiceResult SensorConfigurationService::updatePumpConfig(
    const pump::PumpConfiguration& pumpCfg) {
    storage::PersistedSystemConfig cand = current_;
    cand.pumpConfig                     = pumpCfg;
    return applyTransactionalUpdate(cand, false);
}

ConfigServiceResult SensorConfigurationService::setOperatingModePreference(pump::PumpMode mode) {
    if (mode == pump::PumpMode::PREDICTIVE) {
        lastResult_ = ConfigServiceResult::INVALID_PUMP_CONFIG;
        return lastResult_;
    }
    storage::PersistedSystemConfig cand = current_;
    cand.operatingModePreference        = mode;
    return applyTransactionalUpdate(cand, false);
}

ConfigServiceResult SensorConfigurationService::setInstallationVerified(bool verified) {
    storage::PersistedSystemConfig cand = current_;
    cand.installationVerified           = verified;
    return applyTransactionalUpdate(cand, false);
}

ConfigServiceResult SensorConfigurationService::factoryReset() {
    pumpController_.enterConfigurationPending("factory_reset");
    if (storage_.isInitialized()) {
        storage_.erase();
    }

    current_            = storage::PersistedSystemConfig::createFactoryDefault();
    corruptionDetected_ = false;
    syncSensorEnableFlags(current_.sensorConfig);

    if (storage_.isInitialized()) {
        const storage::StorageStatus st = storage_.save(current_);
        if (st != storage::StorageStatus::OK) {
            pumpController_.exitConfigurationPending(current_.pumpConfig, current_.configRevision,
                                                     true);
            lastResult_ = ConfigServiceResult::PERSISTENCE_FAILED;
            return lastResult_;
        }
    }

    sensorManager_.configure(current_.sensorConfig);
    sensorManager_.init();
    pumpController_.setInstallationVerified(false);
    pumpController_.init(current_.pumpConfig, pump::PumpMode::OFF, current_.configRevision);
    ++configChangeEvents_;
    lastResult_ = ConfigServiceResult::OK;
    return lastResult_;
}

}  // namespace config
}  // namespace tankview
