#include "SensorManager.h"

#include "FloatSwitch/FloatSwitchSensor.h"
#include "PressureHX710/PressureHx710Sensor.h"
#include "ResistiveReed/ResistiveReedSensor.h"

namespace tankview {
namespace sensors {

SensorManager::SensorManager(const hal::IClock& clock)
    : clock_(clock),
      config_(SensorSystemConfiguration::createUnconfigured()),
      tankModel_(),
      consistency_(),
      eventQueue_(),
      pressureDriver_(nullptr),
      reedDriver_(nullptr),
      floatDriver_(nullptr),
      primarySensor_(nullptr),
      secondarySensor_(nullptr),
      thresholdSensor_(nullptr),
      prevPrimaryHealth_(SensorHealthState::UNCONFIGURED),
      prevSecondaryHealth_(SensorHealthState::UNCONFIGURED),
      prevThresholdHealth_(SensorHealthState::UNCONFIGURED),
      prevDiscrepancyConfirmed_(false),
      prevSensorless_(true),
      activeSlot_(SensorSlot::NONE),
      activeMeasurement_(SensorMeasurement::createUnknown(0U, SensorType::NONE)),
      consistencyReport_{ConsistencyStatus::NOT_APPLICABLE, 0U, false, false, false,
                         SensorSlot::NONE, false, 0.0f, 0U},
      sensorless_{true, false, SensorMeasurement::createUnknown(0U, SensorType::NONE), 0U,
                  SensorFaultCode::NOT_CONFIGURED, false},
      initialized_(false) {}

void SensorManager::attachSensors(IWaterLevelSensor* pressureSensor,
                                  IWaterLevelSensor* reedSensor,
                                  IWaterLevelSensor* floatSensor) {
    pressureDriver_ = pressureSensor;
    reedDriver_     = reedSensor;
    floatDriver_    = floatSensor;
}

IWaterLevelSensor* SensorManager::resolveDriverForType(SensorType type) const {
    switch (type) {
        case SensorType::PRESSURE_HX710:
            return pressureDriver_;
        case SensorType::RESISTIVE_REED:
            return reedDriver_;
        case SensorType::FLOAT_SWITCH:
            return floatDriver_;
        case SensorType::NONE:
        case SensorType::ULTRASONIC:
        case SensorType::ANALOG_PRESSURE:
        case SensorType::CAPACITIVE:
        case SensorType::MODBUS:
        default:
            return nullptr;
    }
}

bool SensorManager::configure(const SensorSystemConfiguration& config) {
    config_ = config;
    tankModel_.configure(config_.tankConfig);
    consistency_.configure(config_.consistencyConfig);
    consistency_.reset();

    // Reject duplicate slot assignments of the same concrete sensor type (except NONE).
    auto isDup = [](SensorType a, SensorType b) {
        return a != SensorType::NONE && a == b;
    };
    if (isDup(config_.primaryType, config_.secondaryType) ||
        isDup(config_.primaryType, config_.thresholdType) ||
        isDup(config_.secondaryType, config_.thresholdType)) {
        return false;
    }

    // Reject unsupported future sensor types explicitly rather than faking valid readings.
    auto checkSupported = [](SensorType t) {
        return t == SensorType::NONE || isSensorTypeSupportedInPhase3(t);
    };
    if (!checkSupported(config_.primaryType) || !checkSupported(config_.secondaryType) ||
        !checkSupported(config_.thresholdType)) {
        return false;
    }

    primarySensor_   = resolveDriverForType(config_.primaryType);
    secondarySensor_ = resolveDriverForType(config_.secondaryType);
    thresholdSensor_ = resolveDriverForType(config_.thresholdType);

    // Apply tank model and health thresholds to attached drivers.
    IWaterLevelSensor* allDrivers[3] = {pressureDriver_, reedDriver_, floatDriver_};
    for (size_t i = 0U; i < 3U; ++i) {
        if (allDrivers[i] != nullptr) {
            allDrivers[i]->setTankModel(&tankModel_);
            allDrivers[i]->setHealthThresholds(config_.healthThresholds);
        }
    }

    // Apply concrete configurations where drivers match standard types.
    if (pressureDriver_ != nullptr &&
        pressureDriver_->getSensorType() == SensorType::PRESSURE_HX710) {
        PressureHx710Sensor* drv = static_cast<PressureHx710Sensor*>(pressureDriver_);
        PressureHx710Config pCfg = config_.pressureConfig;
        pCfg.enabled             = pCfg.enabled &&
                       (config_.primaryType == SensorType::PRESSURE_HX710 ||
                        config_.secondaryType == SensorType::PRESSURE_HX710 ||
                        config_.thresholdType == SensorType::PRESSURE_HX710);
        drv->configure(pCfg);
    }

    if (reedDriver_ != nullptr && reedDriver_->getSensorType() == SensorType::RESISTIVE_REED) {
        ResistiveReedSensor* drv = static_cast<ResistiveReedSensor*>(reedDriver_);
        ResistiveReedConfig rCfg = config_.reedConfig;
        rCfg.enabled             = rCfg.enabled &&
                       (config_.primaryType == SensorType::RESISTIVE_REED ||
                        config_.secondaryType == SensorType::RESISTIVE_REED ||
                        config_.thresholdType == SensorType::RESISTIVE_REED);
        drv->configure(rCfg);
    }

    if (floatDriver_ != nullptr && floatDriver_->getSensorType() == SensorType::FLOAT_SWITCH) {
        FloatSwitchSensor* drv = static_cast<FloatSwitchSensor*>(floatDriver_);
        FloatSwitchConfig fCfg = config_.floatConfig;
        fCfg.enabled           = fCfg.enabled &&
                       (config_.primaryType == SensorType::FLOAT_SWITCH ||
                        config_.secondaryType == SensorType::FLOAT_SWITCH ||
                        config_.thresholdType == SensorType::FLOAT_SWITCH);
        drv->configure(fCfg);
    }

    activeSlot_              = SensorSlot::NONE;
    activeMeasurement_       = SensorMeasurement::createUnknown(0U, SensorType::NONE);
    prevDiscrepancyConfirmed_ = false;
    initialized_             = false;
    return true;
}

bool SensorManager::init() {
    const hal::TimeMs nowMs = clock_.millis();
    eventQueue_.clear();

    auto initSlot = [this, nowMs](SensorSlot slot, IWaterLevelSensor* sensor,
                                  SensorHealthState& prevHealth) {
        if (sensor == nullptr) {
            prevHealth = SensorHealthState::UNCONFIGURED;
            return;
        }
        const bool ok = sensor->init();
        prevHealth    = sensor->getHealth();
        if (ok) {
            emitEvent(SensorEventType::SENSOR_INITIALIZED, sensor->getSensorId(),
                      sensor->getSensorType(), slot, sensor->getHealth(), sensor->getLastFault(),
                      nowMs);
            if (sensor->getCalibrationStatus() == CalibrationStatus::UNCALIBRATED ||
                sensor->getCalibrationStatus() == CalibrationStatus::INVALID_CALIBRATION) {
                emitEvent(SensorEventType::CALIBRATION_REQUIRED, sensor->getSensorId(),
                          sensor->getSensorType(), slot, sensor->getHealth(),
                          sensor->getLastFault(), nowMs);
            }
        } else {
            emitEvent(SensorEventType::SENSOR_UNAVAILABLE, sensor->getSensorId(),
                      sensor->getSensorType(), slot, sensor->getHealth(), sensor->getLastFault(),
                      nowMs);
        }
    };

    initSlot(SensorSlot::PRIMARY, primarySensor_, prevPrimaryHealth_);
    initSlot(SensorSlot::SECONDARY, secondarySensor_, prevSecondaryHealth_);
    initSlot(SensorSlot::THRESHOLD, thresholdSensor_, prevThresholdHealth_);

    initialized_ = true;
    selectActiveSource(nowMs);
    return true;
}

void SensorManager::emitEvent(SensorEventType type, uint8_t sensorId, SensorType sensorType,
                              SensorSlot slot, SensorHealthState health, SensorFaultCode fault,
                              hal::TimeMs nowMs, float value) {
    eventQueue_.push({type, sensorId, sensorType, slot, health, fault, nowMs, value});
}

void SensorManager::pollSlot(SensorSlot slot, IWaterLevelSensor* sensor,
                             SensorHealthState& prevHealth, hal::TimeMs nowMs) {
    if (sensor == nullptr) {
        return;
    }

    const bool updated = sensor->poll(nowMs);
    sensor->evaluateFreshness(nowMs);

    const SensorHealthState curHealth = sensor->getHealth();
    const SensorMeasurement& m        = sensor->getLastMeasurement();

    if (curHealth != prevHealth) {
        if (curHealth == SensorHealthState::FAULTY || curHealth == SensorHealthState::STALE) {
            emitEvent(SensorEventType::SENSOR_FAULT_DETECTED, sensor->getSensorId(),
                      sensor->getSensorType(), slot, curHealth, m.faultCode, nowMs);
        } else if (curHealth == SensorHealthState::UNAVAILABLE) {
            emitEvent(SensorEventType::SENSOR_UNAVAILABLE, sensor->getSensorId(),
                      sensor->getSensorType(), slot, curHealth, m.faultCode, nowMs);
        } else if (curHealth == SensorHealthState::CALIBRATION_REQUIRED) {
            emitEvent(SensorEventType::CALIBRATION_REQUIRED, sensor->getSensorId(),
                      sensor->getSensorType(), slot, curHealth, m.faultCode, nowMs);
        } else if ((prevHealth == SensorHealthState::FAULTY ||
                    prevHealth == SensorHealthState::UNAVAILABLE ||
                    prevHealth == SensorHealthState::STALE) &&
                   (curHealth == SensorHealthState::HEALTHY ||
                    curHealth == SensorHealthState::DEGRADED)) {
            emitEvent(SensorEventType::SENSOR_RECOVERED, sensor->getSensorId(),
                      sensor->getSensorType(), slot, curHealth, SensorFaultCode::NONE, nowMs);
        }
        prevHealth = curHealth;
    }

    if (updated && m.measurementValid) {
        emitEvent(SensorEventType::MEASUREMENT_UPDATED, sensor->getSensorId(),
                  sensor->getSensorType(), slot, curHealth, m.faultCode, nowMs,
                  m.waterLevelPct.valueOr(0.0f));
    }

    // Float switch threshold crossing notification
    if (sensor->getSensorType() == SensorType::FLOAT_SWITCH) {
        const FloatSwitchSensor* fs = static_cast<const FloatSwitchSensor*>(sensor);
        if (fs->hasCrossedThreshold()) {
            emitEvent(SensorEventType::WATER_LEVEL_THRESHOLD_CROSSED, sensor->getSensorId(),
                      sensor->getSensorType(), slot, curHealth, m.faultCode, nowMs,
                      m.thresholdLevelPct.valueOr(0.0f));
        }
    }
}

bool SensorManager::isSlotUsableAsSource(const IWaterLevelSensor* sensor,
                                         const SensorMeasurement& m) const {
    if (sensor == nullptr || !m.measurementValid || !sensor->isCalibrationValid()) {
        return false;
    }
    // Never accept simulated measurements as trusted production readings unless explicitly permitted.
    if (m.source == MeasurementSource::SIMULATED && !config_.allowSimulatedSource) {
        return false;
    }
    const SensorHealthState h = sensor->getHealth();
    return (h == SensorHealthState::HEALTHY || h == SensorHealthState::DEGRADED ||
            h == SensorHealthState::SUSPECT);
}

void SensorManager::selectActiveSource(hal::TimeMs nowMs) {
    const SensorSlot previousSlot = activeSlot_;
    SensorSlot chosenSlot         = SensorSlot::NONE;
    IWaterLevelSensor* chosenDrv  = nullptr;

    // Priority: PRIMARY -> SECONDARY -> THRESHOLD (without fabricating continuous % for float!)
    if (primarySensor_ != nullptr &&
        isSlotUsableAsSource(primarySensor_, primarySensor_->getLastMeasurement())) {
        chosenSlot = SensorSlot::PRIMARY;
        chosenDrv  = primarySensor_;
    } else if (secondarySensor_ != nullptr &&
               isSlotUsableAsSource(secondarySensor_, secondarySensor_->getLastMeasurement())) {
        chosenSlot = SensorSlot::SECONDARY;
        chosenDrv  = secondarySensor_;
    } else if (thresholdSensor_ != nullptr &&
               isSlotUsableAsSource(thresholdSensor_, thresholdSensor_->getLastMeasurement())) {
        chosenSlot = SensorSlot::THRESHOLD;
        chosenDrv  = thresholdSensor_;
    }

    activeSlot_ = chosenSlot;

    if (chosenDrv != nullptr) {
        activeMeasurement_         = chosenDrv->getLastMeasurement();
        activeMeasurement_.ageMs   = (nowMs >= activeMeasurement_.timestampMs)
                                         ? (nowMs - activeMeasurement_.timestampMs)
                                         : 0U;

        // Preserve latest valid measurement for future sensorless diagnostics / PredictionEngine.
        sensorless_.active                      = false;
        sensorless_.hasLastValidMeasurement     = true;
        sensorless_.lastValidMeasurement        = activeMeasurement_;
        sensorless_.lastValidAgeMs              = 0U;
        sensorless_.unavailableReason           = SensorFaultCode::NONE;
        sensorless_.predictiveFallbackEvaluated = false;
        prevSensorless_                         = false;

        if (chosenSlot != previousSlot) {
            emitEvent(SensorEventType::MEASUREMENT_SOURCE_CHANGED, chosenDrv->getSensorId(),
                      chosenDrv->getSensorType(), chosenSlot, activeMeasurement_.health,
                      activeMeasurement_.faultCode, nowMs,
                      activeMeasurement_.waterLevelPct.valueOr(0.0f));
        }
        return;
    }

    // Foundational sensorless operating state: no valid trusted measurement is available.
    SensorFaultCode reason = SensorFaultCode::NOT_CONFIGURED;
    SensorType reportedType = SensorType::NONE;
    SensorHealthState reportedHealth = SensorHealthState::UNCONFIGURED;

    if (primarySensor_ != nullptr) {
        reportedType   = primarySensor_->getSensorType();
        reportedHealth = primarySensor_->getHealth();
        reason         = primarySensor_->getLastFault();
        if (reason == SensorFaultCode::NONE) {
            reason = SensorFaultCode::NOT_INITIALIZED;
        }
    } else if (secondarySensor_ != nullptr) {
        reportedType   = secondarySensor_->getSensorType();
        reportedHealth = secondarySensor_->getHealth();
        reason         = secondarySensor_->getLastFault();
    } else if (thresholdSensor_ != nullptr) {
        reportedType   = thresholdSensor_->getSensorType();
        reportedHealth = thresholdSensor_->getHealth();
        reason         = thresholdSensor_->getLastFault();
    }

    activeMeasurement_        = SensorMeasurement::createUnknown(0U, reportedType);
    activeMeasurement_.health = reportedHealth;
    activeMeasurement_.faultCode = reason;
    activeMeasurement_.timestampMs = nowMs;

    // Preserve raw diagnostics of primary sensor if calibration is required (without marking valid!).
    if (primarySensor_ != nullptr &&
        primarySensor_->getHealth() == SensorHealthState::CALIBRATION_REQUIRED) {
        const SensorMeasurement& pm          = primarySensor_->getLastMeasurement();
        activeMeasurement_.sensorId          = pm.sensorId;
        activeMeasurement_.source            = pm.source;
        activeMeasurement_.rawAdc            = pm.rawAdc;
        activeMeasurement_.rawVoltageMv      = pm.rawVoltageMv;
        activeMeasurement_.resistanceOhms    = pm.resistanceOhms;
        activeMeasurement_.calibrationStatus = pm.calibrationStatus;
    }

    sensorless_.active                      = true;
    sensorless_.unavailableReason           = reason;
    sensorless_.predictiveFallbackEvaluated = false;
    if (sensorless_.hasLastValidMeasurement) {
        sensorless_.lastValidAgeMs = (nowMs >= sensorless_.lastValidMeasurement.timestampMs)
                                         ? (nowMs - sensorless_.lastValidMeasurement.timestampMs)
                                         : 0U;
    }

    if (previousSlot != SensorSlot::NONE) {
        emitEvent(SensorEventType::MEASUREMENT_SOURCE_CHANGED, 0U, SensorType::NONE,
                  SensorSlot::NONE, reportedHealth, reason, nowMs);
    }
    if (!prevSensorless_) {
        prevSensorless_ = true;
        emitEvent(SensorEventType::ALL_MEASUREMENTS_UNAVAILABLE, 0U, reportedType,
                  SensorSlot::NONE, reportedHealth, reason, nowMs);
    }
}

void SensorManager::poll() {
    if (!initialized_) {
        return;
    }

    const hal::TimeMs nowMs = clock_.millis();
    pollSlot(SensorSlot::PRIMARY, primarySensor_, prevPrimaryHealth_, nowMs);
    pollSlot(SensorSlot::SECONDARY, secondarySensor_, prevSecondaryHealth_, nowMs);
    pollSlot(SensorSlot::THRESHOLD, thresholdSensor_, prevThresholdHealth_, nowMs);

    // Evaluate cross-sensor consistency across fresh valid readings.
    const SensorMeasurement* pMeas =
        (primarySensor_ != nullptr) ? &primarySensor_->getLastMeasurement() : nullptr;
    const SensorMeasurement* sMeas =
        (secondarySensor_ != nullptr) ? &secondarySensor_->getLastMeasurement() : nullptr;
    const SensorMeasurement* tMeas =
        (thresholdSensor_ != nullptr) ? &thresholdSensor_->getLastMeasurement() : nullptr;

    consistencyReport_ = consistency_.evaluate(pMeas, sMeas, tMeas, nowMs);

    const bool discrepancyConfirmed =
        (consistencyReport_.status == ConsistencyStatus::DISCREPANCY_CONFIRMED);
    if (discrepancyConfirmed) {
        if (consistencyReport_.suspectedCulprit == SensorSlot::PRIMARY &&
            primarySensor_ != nullptr) {
            primarySensor_->setDiscrepancyActive(true, nowMs);
        } else if (consistencyReport_.suspectedCulprit == SensorSlot::SECONDARY &&
                   secondarySensor_ != nullptr) {
            secondarySensor_->setDiscrepancyActive(true, nowMs);
        } else if (consistencyReport_.suspectedCulprit == SensorSlot::THRESHOLD &&
                   thresholdSensor_ != nullptr) {
            thresholdSensor_->setDiscrepancyActive(true, nowMs);
        } else if (consistencyReport_.unresolvedDisagreement) {
            // Unresolved 2-way tie: mark both participants SUSPECT without blaming one arbitrarily.
            if (primarySensor_ != nullptr &&
                (consistencyReport_.primaryVsSecondaryMismatch ||
                 consistencyReport_.primaryVsThresholdMismatch)) {
                primarySensor_->setDiscrepancyActive(true, nowMs);
            }
            if (secondarySensor_ != nullptr &&
                (consistencyReport_.primaryVsSecondaryMismatch ||
                 consistencyReport_.secondaryVsThresholdMismatch)) {
                secondarySensor_->setDiscrepancyActive(true, nowMs);
            }
            if (thresholdSensor_ != nullptr &&
                (consistencyReport_.primaryVsThresholdMismatch ||
                 consistencyReport_.secondaryVsThresholdMismatch)) {
                thresholdSensor_->setDiscrepancyActive(true, nowMs);
            }
        }

        if (!prevDiscrepancyConfirmed_) {
            emitEvent(SensorEventType::SENSOR_DISCREPANCY_DETECTED, 0U, SensorType::NONE,
                      consistencyReport_.suspectedCulprit, SensorHealthState::SUSPECT,
                      SensorFaultCode::DISCREPANCY_DETECTED, nowMs,
                      consistencyReport_.maxObservedDeltaPct);
        }
    } else if (prevDiscrepancyConfirmed_) {
        if (primarySensor_ != nullptr) {
            primarySensor_->setDiscrepancyActive(false, nowMs);
        }
        if (secondarySensor_ != nullptr) {
            secondarySensor_->setDiscrepancyActive(false, nowMs);
        }
        if (thresholdSensor_ != nullptr) {
            thresholdSensor_->setDiscrepancyActive(false, nowMs);
        }
    }
    prevDiscrepancyConfirmed_ = discrepancyConfirmed;

    selectActiveSource(nowMs);
}

const SensorMeasurement* SensorManager::getSlotMeasurement(SensorSlot slot) const {
    IWaterLevelSensor* drv = getSlotSensor(slot);
    return (drv != nullptr) ? &drv->getLastMeasurement() : nullptr;
}

IWaterLevelSensor* SensorManager::getSlotSensor(SensorSlot slot) const {
    switch (slot) {
        case SensorSlot::PRIMARY:
            return primarySensor_;
        case SensorSlot::SECONDARY:
            return secondarySensor_;
        case SensorSlot::THRESHOLD:
            return thresholdSensor_;
        case SensorSlot::NONE:
        default:
            return nullptr;
    }
}

size_t SensorManager::getConfiguredSlotCount() const {
    size_t n = 0U;
    if (primarySensor_ != nullptr) {
        ++n;
    }
    if (secondarySensor_ != nullptr) {
        ++n;
    }
    if (thresholdSensor_ != nullptr) {
        ++n;
    }
    return n;
}

}  // namespace sensors
}  // namespace tankview
