#include "FloatSwitch/FloatSwitchSensor.h"

#include <math.h>

namespace tankview {
namespace sensors {

FloatSwitchSensor::FloatSwitchSensor(uint8_t sensorId, hal::IGpio& gpio, const hal::IClock& clock,
                                     MeasurementSource sourceTag)
    : sensorId_(sensorId),
      gpio_(gpio),
      clock_(clock),
      sourceTag_(sourceTag),
      config_(FloatSwitchConfig::createDefaultDisabled()),
      tankModel_(nullptr),
      health_(),
      calibrationStatus_(CalibrationStatus::UNCONFIGURED),
      lastMeasurement_(SensorMeasurement::createUnknown(sensorId, SensorType::FLOAT_SWITCH)),
      initialized_(false),
      rawActive_(false),
      debouncedActive_(false),
      hasDebouncedState_(false),
      thresholdCrossedThisPoll_(false),
      lastRawChangeMs_(0U),
      chatterWindowStartMs_(0U),
      transitionsInWindow_(0U) {}

bool FloatSwitchSensor::validateConfig(const FloatSwitchConfig& cfg) const {
    if (!cfg.enabled) {
        return true;
    }
    if (cfg.pin < 0) {
        return false;
    }
    if (!isfinite(cfg.thresholdLevelPct) || cfg.thresholdLevelPct < 0.0f ||
        cfg.thresholdLevelPct > 100.0f) {
        return false;
    }
    if (cfg.chatterMaxTransitions == 0U || cfg.chatterWindowMs == 0U) {
        return false;
    }
    return true;
}

bool FloatSwitchSensor::configure(const FloatSwitchConfig& config) {
    config_      = config;
    initialized_ = false;

    if (!config_.enabled) {
        calibrationStatus_ = CalibrationStatus::UNCONFIGURED;
        health_.reset(SensorHealthState::UNCONFIGURED);
        lastMeasurement_ = SensorMeasurement::createUnknown(sensorId_, SensorType::FLOAT_SWITCH);
        return true;
    }

    if (!validateConfig(config_)) {
        calibrationStatus_ = CalibrationStatus::INVALID_CALIBRATION;
        health_.reset(SensorHealthState::FAULTY);
        health_.recordFailure(clock_.millis(), SensorFaultCode::INVALID_CONFIGURATION, false, true);
        lastMeasurement_                   = SensorMeasurement::createUnknown(sensorId_, SensorType::FLOAT_SWITCH);
        lastMeasurement_.calibrationStatus = calibrationStatus_;
        lastMeasurement_.health            = health_.getState();
        lastMeasurement_.faultCode         = SensorFaultCode::INVALID_CONFIGURATION;
        lastMeasurement_.faultConfirmed    = true;
        return false;
    }

    // Binary float switch is calibrated once thresholdLevelPct & polarity are validly configured.
    calibrationStatus_ = CalibrationStatus::CALIBRATED;
    health_.reset(SensorHealthState::INITIALIZING);
    health_.setCalibrationStatus(calibrationStatus_);
    return true;
}

bool FloatSwitchSensor::init() {
    if (!config_.enabled) {
        initialized_ = false;
        return false;
    }
    if (!validateConfig(config_)) {
        configure(config_);
        return false;
    }

    // GPIO39 is input-only with no internal pull resistor on ESP32 -> configure floating input
    // and rely on the mandatory external pull-up or pull-down resistor.
    const hal::HalStatus st = gpio_.configure(config_.pin, hal::PinMode::GPIO_INPUT_FLOATING);
    if (st != hal::HalStatus::OK) {
        initialized_ = false;
        health_.setUnavailable(SensorFaultCode::NOT_INITIALIZED);
        lastMeasurement_.health           = health_.getState();
        lastMeasurement_.faultCode        = SensorFaultCode::NOT_INITIALIZED;
        lastMeasurement_.measurementValid = false;
        return false;
    }

    const hal::TimeMs nowMs = clock_.millis();
    rawActive_              = readLogicalActive();
    debouncedActive_        = rawActive_;
    hasDebouncedState_      = true;
    lastRawChangeMs_        = nowMs;
    chatterWindowStartMs_   = nowMs;
    transitionsInWindow_    = 0U;
    initialized_            = true;

    health_.setCalibrationStatus(CalibrationStatus::CALIBRATED);
    updateMeasurement(nowMs, debouncedActive_, true);
    return true;
}

bool FloatSwitchSensor::readLogicalActive() const {
    const bool pinHigh = gpio_.read(config_.pin);
    // Step 1: Electrical polarity -> closed/asserted contact
    const bool electricallyAsserted = config_.activeHigh ? pinHigh : !pinHigh;
    // Step 2: Switch type (NO vs NC) -> logical water-actuated state
    return config_.normallyOpen ? electricallyAsserted : !electricallyAsserted;
}

void FloatSwitchSensor::updateMeasurement(hal::TimeMs nowMs, bool active, bool stable) {
    health_.recordSuccess(nowMs, stable, !stable,
                          stable ? SensorFaultCode::NONE : SensorFaultCode::UNSTABLE_INPUT);

    SensorMeasurement m  = SensorMeasurement::createUnknown(sensorId_, SensorType::FLOAT_SWITCH);
    m.category           = MeasurementCategory::BINARY_THRESHOLD;
    m.source             = sourceTag_;
    m.rawAdc             = OptionalInt32::some(gpio_.read(config_.pin) ? 1 : 0);
    m.thresholdReached   = OptionalBool::some(active);
    m.thresholdLevelPct  = OptionalFloat::some(config_.thresholdLevelPct);

    // Explicitly expose bounded interval rather than inventing 0% or 100% as a continuous level!
    const bool aboveOrEqual = config_.detectsAtOrAbove ? active : !active;
    if (aboveOrEqual) {
        m.minPossibleLevelPct = OptionalFloat::some(config_.thresholdLevelPct);
        m.maxPossibleLevelPct = OptionalFloat::some(100.0f);
    } else {
        m.minPossibleLevelPct = OptionalFloat::some(0.0f);
        m.maxPossibleLevelPct = OptionalFloat::some(config_.thresholdLevelPct);
    }

    // waterLevelPct intentionally remains OptionalFloat::none() for a single binary float switch.
    m.uncertaintyPct    = OptionalFloat::some((m.maxPossibleLevelPct.value -
                                               m.minPossibleLevelPct.value) * 0.5f);
    m.timestampMs       = nowMs;
    m.ageMs             = 0U;
    m.measurementValid  = health_.isTrusted() || (health_.getState() == SensorHealthState::SUSPECT);
    m.isStable          = stable;
    m.calibrationStatus = calibrationStatus_;
    m.health            = health_.getState();
    m.faultCode         = health_.getMetrics().lastFault;
    m.faultConfirmed    = health_.getMetrics().faultConfirmed;

    lastMeasurement_ = m;
}

bool FloatSwitchSensor::poll(hal::TimeMs nowMs) {
    thresholdCrossedThisPoll_ = false;
    if (!config_.enabled || !initialized_) {
        return false;
    }

    const bool sample = readLogicalActive();
    if (sample != rawActive_) {
        rawActive_      = sample;
        lastRawChangeMs_ = nowMs;

        if ((nowMs - chatterWindowStartMs_) > config_.chatterWindowMs) {
            chatterWindowStartMs_ = nowMs;
            transitionsInWindow_  = 1U;
        } else {
            ++transitionsInWindow_;
        }
    } else if ((nowMs - chatterWindowStartMs_) > config_.chatterWindowMs) {
        chatterWindowStartMs_ = nowMs;
        transitionsInWindow_  = 0U;
    }

    // Check excessive chattering / unstable electrical contact
    if (transitionsInWindow_ >= config_.chatterMaxTransitions) {
        health_.recordFailure(nowMs, SensorFaultCode::EXCESSIVE_SWITCHING, false, false);
        lastMeasurement_.measurementValid = false;
        lastMeasurement_.isStable         = false;
        lastMeasurement_.health           = health_.getState();
        lastMeasurement_.faultCode        = SensorFaultCode::EXCESSIVE_SWITCHING;
        lastMeasurement_.faultConfirmed   = health_.getMetrics().faultConfirmed;
        lastMeasurement_.ageMs            = nowMs - health_.getMetrics().lastSuccessMs;
        return true;
    }

    const bool stable = (nowMs - lastRawChangeMs_) >= config_.debounceMs;
    if (stable && (!hasDebouncedState_ || debouncedActive_ != rawActive_)) {
        if (hasDebouncedState_ && debouncedActive_ != rawActive_) {
            thresholdCrossedThisPoll_ = true;
        }
        debouncedActive_   = rawActive_;
        hasDebouncedState_ = true;
    }

    if (hasDebouncedState_) {
        updateMeasurement(nowMs, debouncedActive_, stable);
        return true;
    }

    return false;
}

bool FloatSwitchSensor::isAvailable() const {
    return config_.enabled && initialized_ &&
           health_.getState() != SensorHealthState::UNAVAILABLE &&
           health_.getState() != SensorHealthState::FAULTY;
}

void FloatSwitchSensor::setDiscrepancyActive(bool active, hal::TimeMs nowMs) {
    if (active) {
        health_.recordDiscrepancy(nowMs);
    } else {
        health_.clearDiscrepancy();
    }
    lastMeasurement_.health    = health_.getState();
    lastMeasurement_.faultCode = health_.getMetrics().lastFault;
}

bool FloatSwitchSensor::evaluateFreshness(hal::TimeMs nowMs) {
    const bool wentStale   = health_.evaluateFreshness(nowMs);
    lastMeasurement_.ageMs = health_.getMetrics().measurementAgeMs;
    if (wentStale) {
        lastMeasurement_.measurementValid = false;
        lastMeasurement_.health           = health_.getState();
        lastMeasurement_.faultCode        = SensorFaultCode::STALE_MEASUREMENT;
        lastMeasurement_.faultConfirmed   = true;
    }
    return wentStale;
}

void FloatSwitchSensor::getDiagnostics(SensorDiagnostics& outDiag, hal::TimeMs nowMs) const {
    const SensorHealthMetrics& hm = health_.getMetrics();
    outDiag.sensorId              = sensorId_;
    outDiag.sensorType            = SensorType::FLOAT_SWITCH;
    outDiag.enabled               = config_.enabled;
    outDiag.initialized           = initialized_;
    outDiag.calibrationStatus     = calibrationStatus_;
    outDiag.health                = hm.state;
    outDiag.activeFault           = hm.lastFault;
    outDiag.faultConfirmed        = hm.faultConfirmed;
    outDiag.source                = sourceTag_;
    outDiag.sampleCount           = hm.successCount;
    outDiag.errorCount            = hm.failureCount;
    outDiag.lastSuccessMs         = hm.lastSuccessMs;
    outDiag.measurementAgeMs      = hm.hasEverSucceeded ? (nowMs - hm.lastSuccessMs) : 0U;
    outDiag.lastRawAdc            = lastMeasurement_.rawAdc;
    outDiag.lastFilteredValue     = lastMeasurement_.thresholdLevelPct;
    outDiag.lastNormalizedLevelPct = lastMeasurement_.waterLevelPct;
}

}  // namespace sensors
}  // namespace tankview
