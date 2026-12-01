#include "ResistiveReed/ResistiveReedSensor.h"

#include <math.h>

namespace tankview {
namespace sensors {

ResistiveReedSensor::ResistiveReedSensor(uint8_t sensorId, hal::IAdc& adc, const hal::IClock& clock,
                                         MeasurementSource sourceTag)
    : sensorId_(sensorId),
      adc_(adc),
      clock_(clock),
      sourceTag_(sourceTag),
      config_(ResistiveReedConfig::createDefaultDisabled()),
      tankModel_(nullptr),
      health_(),
      calibrationStatus_(CalibrationStatus::UNCONFIGURED),
      lastMeasurement_(SensorMeasurement::createUnknown(sensorId, SensorType::RESISTIVE_REED)),
      medianFilter_(5U),
      avgFilter_(4U),
      stability_(25.0f, 3U),
      initialized_(false),
      hasPolled_(false),
      lastSampleMs_(0U),
      confirmedStepIndex_(-1),
      pendingStepIndex_(-1),
      pendingStepCount_(0U),
      betweenStepCount_(0U),
      lastFilteredMv_(OptionalFloat::none()) {}

void ResistiveReedSensor::evaluateCalibrationStatus() {
    if (!config_.enabled) {
        calibrationStatus_ = CalibrationStatus::UNCONFIGURED;
        health_.reset(SensorHealthState::UNCONFIGURED);
        return;
    }
    if (config_.calibration.stepCount == 0U) {
        calibrationStatus_ = CalibrationStatus::UNCALIBRATED;
    } else if (config_.calibration.isValid()) {
        calibrationStatus_ = CalibrationStatus::CALIBRATED;
    } else {
        calibrationStatus_ = CalibrationStatus::INVALID_CALIBRATION;
    }
    health_.setCalibrationStatus(calibrationStatus_);
}

bool ResistiveReedSensor::configure(const ResistiveReedConfig& config) {
    config_            = config;
    initialized_       = false;
    hasPolled_         = false;
    confirmedStepIndex_ = -1;
    pendingStepIndex_   = -1;
    pendingStepCount_   = 0U;
    betweenStepCount_   = 0U;

    medianFilter_.setWindowSize(config_.medianWindow == 0U ? 3U : config_.medianWindow);
    avgFilter_.setWindowSize(config_.averageWindow == 0U ? 1U : config_.averageWindow);
    stability_.configure(config_.stabilityToleranceMv, 3U);

    if (!config_.enabled) {
        calibrationStatus_ = CalibrationStatus::UNCONFIGURED;
        health_.reset(SensorHealthState::UNCONFIGURED);
        lastMeasurement_ = SensorMeasurement::createUnknown(sensorId_, SensorType::RESISTIVE_REED);
        return true;
    }

    if (config_.adcPin < 0 || config_.sampleIntervalMs == 0U) {
        calibrationStatus_ = CalibrationStatus::INVALID_CALIBRATION;
        health_.recordFailure(clock_.millis(), SensorFaultCode::INVALID_CONFIGURATION, false, true);
        return false;
    }

    health_.reset(SensorHealthState::INITIALIZING);
    evaluateCalibrationStatus();
    lastMeasurement_                   = SensorMeasurement::createUnknown(sensorId_, SensorType::RESISTIVE_REED);
    lastMeasurement_.calibrationStatus = calibrationStatus_;
    lastMeasurement_.health            = health_.getState();
    lastMeasurement_.faultCode         = health_.getMetrics().lastFault;
    return true;
}

bool ResistiveReedSensor::setCalibration(const calibration::ReedCalibrationTable& table) {
    config_.calibration = table;
    confirmedStepIndex_ = -1;
    pendingStepIndex_   = -1;
    pendingStepCount_   = 0U;
    evaluateCalibrationStatus();
    return calibrationStatus_ == CalibrationStatus::CALIBRATED;
}

bool ResistiveReedSensor::init() {
    if (!config_.enabled) {
        initialized_ = false;
        return false;
    }
    if (!adc_.isAvailable()) {
        if (adc_.init() != hal::HalStatus::OK) {
            initialized_ = false;
            health_.setUnavailable(SensorFaultCode::COMM_FAILURE);
            lastMeasurement_.health    = health_.getState();
            lastMeasurement_.faultCode = SensorFaultCode::COMM_FAILURE;
            return false;
        }
    }

    medianFilter_.reset();
    avgFilter_.reset();
    stability_.reset();
    confirmedStepIndex_ = -1;
    pendingStepIndex_   = -1;
    pendingStepCount_   = 0U;
    betweenStepCount_   = 0U;
    hasPolled_          = false;
    initialized_        = true;
    evaluateCalibrationStatus();
    return true;
}

void ResistiveReedSensor::recordInvalidSample(hal::TimeMs nowMs, SensorFaultCode fault,
                                              bool isCommError, OptionalInt32 rawAdc,
                                              OptionalFloat mv, OptionalFloat resistance) {
    health_.recordFailure(nowMs, fault, isCommError, false);
    SensorMeasurement m  = SensorMeasurement::createUnknown(sensorId_, SensorType::RESISTIVE_REED);
    m.source             = sourceTag_;
    m.rawAdc             = rawAdc;
    m.rawVoltageMv       = mv;
    m.resistanceOhms     = resistance;
    m.timestampMs        = nowMs;
    m.ageMs              = health_.getMetrics().measurementAgeMs;
    m.measurementValid   = false;
    m.isStable           = false;
    m.calibrationStatus  = calibrationStatus_;
    m.health             = health_.getState();
    m.faultCode          = fault;
    m.faultConfirmed     = health_.getMetrics().faultConfirmed;
    lastMeasurement_     = m;
}

bool ResistiveReedSensor::poll(hal::TimeMs nowMs) {
    if (!config_.enabled || !initialized_) {
        return false;
    }
    if (hasPolled_ && (nowMs - lastSampleMs_) < config_.sampleIntervalMs) {
        return false;
    }
    hasPolled_    = true;
    lastSampleMs_ = nowMs;

    int32_t rawAdc = 0;
    float   mv     = 0.0f;
    const hal::HalStatus rawSt = adc_.readRaw(static_cast<uint8_t>(config_.adcPin), rawAdc);
    const hal::HalStatus mvSt  = adc_.readMillivolts(static_cast<uint8_t>(config_.adcPin), mv);

    if (rawSt != hal::HalStatus::OK || mvSt != hal::HalStatus::OK || !isfinite(mv)) {
        recordInvalidSample(nowMs, SensorFaultCode::COMM_FAILURE, true,
                            OptionalInt32::none(), OptionalFloat::none(), OptionalFloat::none());
        return true;
    }

    const float medMv      = medianFilter_.push(mv);
    const float filteredMv = avgFilter_.push(medMv);
    const float spreadMv   = avgFilter_.peakToPeak();
    const bool  stable     = stability_.update(filteredMv);
    lastFilteredMv_        = OptionalFloat::some(filteredMv);

    const OptionalFloat resistance = calibration::ReedCalibrationTable::resistanceFromVoltage(
        config_.calibration.supplyVoltageMv, config_.calibration.pullupResistanceOhms, filteredMv);

    // If uncalibrated or invalid calibration: expose raw ADC, mV, and resistance safely
    // while keeping measurementValid = false and health = CALIBRATION_REQUIRED.
    if (calibrationStatus_ != CalibrationStatus::CALIBRATED) {
        SensorMeasurement m = SensorMeasurement::createUnknown(sensorId_, SensorType::RESISTIVE_REED);
        m.source            = sourceTag_;
        m.rawAdc            = OptionalInt32::some(rawAdc);
        m.rawVoltageMv      = OptionalFloat::some(filteredMv);
        m.resistanceOhms    = resistance;
        m.timestampMs       = nowMs;
        m.ageMs             = 0U;
        m.measurementValid  = false;
        m.isStable          = stable;
        m.calibrationStatus = calibrationStatus_;
        m.health            = SensorHealthState::CALIBRATION_REQUIRED;
        m.faultCode         = (calibrationStatus_ == CalibrationStatus::INVALID_CALIBRATION)
                                  ? SensorFaultCode::CALIBRATION_INVALID
                                  : SensorFaultCode::CALIBRATION_MISSING;
        m.faultConfirmed    = (calibrationStatus_ == CalibrationStatus::INVALID_CALIBRATION);
        lastMeasurement_    = m;
        return true;
    }

    // Check ADC saturation & electrically distinguishable short/open circuit faults.
    const bool atLowSat = (rawAdc <= 2) || (filteredMv <= config_.calibration.adcLowSaturationMv);
    const bool atHighSat = (rawAdc >= (adc_.getMaxRawValue() - 2)) ||
                           (filteredMv >= config_.calibration.adcHighSaturationMv);

    if (atLowSat && config_.calibration.isShortCircuitDistinguishable()) {
        recordInvalidSample(nowMs, SensorFaultCode::SHORT_CIRCUIT, false,
                            OptionalInt32::some(rawAdc), OptionalFloat::some(filteredMv),
                            resistance);
        return true;
    }
    if (atHighSat && config_.calibration.isOpenCircuitDistinguishable()) {
        recordInvalidSample(nowMs, SensorFaultCode::OPEN_CIRCUIT, false,
                            OptionalInt32::some(rawAdc), OptionalFloat::some(filteredMv),
                            resistance);
        return true;
    }

    // Excessive electrical noise check
    const bool noisy = (avgFilter_.getCount() >= 3U) && (spreadMv > config_.maxNoiseSpreadMv);
    if (noisy) {
        recordInvalidSample(nowMs, SensorFaultCode::EXCESSIVE_NOISE, false,
                            OptionalInt32::some(rawAdc), OptionalFloat::some(filteredMv),
                            resistance);
        return true;
    }

    // Step detection with hysteresis and transition debouncing
    const int matchedIdx = config_.calibration.findStepForVoltage(
        filteredMv, confirmedStepIndex_, config_.hysteresisMv);

    if (matchedIdx < 0) {
        ++betweenStepCount_;
        // Allow brief transient readings between reed switches before flagging fault.
        if (betweenStepCount_ <= config_.stepDebounceSamples && confirmedStepIndex_ >= 0) {
            lastMeasurement_.rawAdc       = OptionalInt32::some(rawAdc);
            lastMeasurement_.rawVoltageMv = OptionalFloat::some(filteredMv);
            lastMeasurement_.resistanceOhms = resistance;
            lastMeasurement_.isStable     = false;
            lastMeasurement_.ageMs        = nowMs - health_.getMetrics().lastSuccessMs;
            return true;
        }
        recordInvalidSample(nowMs,
                            resistance.hasValue() ? SensorFaultCode::UNRECOGNIZED_STEP
                                                  : SensorFaultCode::INVALID_RESISTANCE,
                            false, OptionalInt32::some(rawAdc), OptionalFloat::some(filteredMv),
                            resistance);
        return true;
    }

    betweenStepCount_ = 0U;
    if (confirmedStepIndex_ < 0) {
        confirmedStepIndex_ = matchedIdx;
        pendingStepIndex_   = matchedIdx;
        pendingStepCount_   = 0U;
    } else if (matchedIdx != confirmedStepIndex_) {
        if (pendingStepIndex_ == matchedIdx) {
            ++pendingStepCount_;
        } else {
            pendingStepIndex_ = matchedIdx;
            pendingStepCount_ = 1U;
        }
        const uint8_t req = (config_.stepDebounceSamples < 1U) ? 1U : config_.stepDebounceSamples;
        if (pendingStepCount_ >= req) {
            confirmedStepIndex_ = matchedIdx;
            pendingStepCount_   = 0U;
        }
    } else {
        pendingStepIndex_ = confirmedStepIndex_;
        pendingStepCount_ = 0U;
    }

    const calibration::ReedStepEntry& step = config_.calibration.steps[confirmedStepIndex_];
    health_.recordSuccess(nowMs, stable, false, SensorFaultCode::NONE);

    SensorMeasurement m   = SensorMeasurement::createUnknown(sensorId_, SensorType::RESISTIVE_REED);
    m.category            = MeasurementCategory::DISCRETE;
    m.source              = sourceTag_;
    m.rawAdc              = OptionalInt32::some(rawAdc);
    m.rawVoltageMv        = OptionalFloat::some(filteredMv);
    m.resistanceOhms      = resistance;
    m.discreteStepId      = OptionalUint8::some(step.stepId);
    m.waterLevelPct       = OptionalFloat::some(step.levelPercent);
    m.minPossibleLevelPct = OptionalFloat::some(step.minLevelPercent);
    m.maxPossibleLevelPct = OptionalFloat::some(step.maxLevelPercent);
    m.uncertaintyPct      = OptionalFloat::some((step.maxLevelPercent - step.minLevelPercent) * 0.5f);

    if (step.depthMeters.hasValue()) {
        m.waterDepthMeters = step.depthMeters;
    } else if (tankModel_ != nullptr && tankModel_->isConfigured()) {
        m.waterDepthMeters = tankModel_->depthFromPercent(step.levelPercent);
    }

    if (step.volumeLiters.hasValue()) {
        m.waterVolumeLiters = step.volumeLiters;
    } else if (tankModel_ != nullptr && tankModel_->isConfigured() && m.waterDepthMeters.hasValue()) {
        m.waterVolumeLiters = tankModel_->computeVolumeLiters(m.waterDepthMeters.value);
    }

    m.timestampMs       = nowMs;
    m.ageMs             = 0U;
    m.measurementValid  = health_.isTrusted() || (health_.getState() == SensorHealthState::SUSPECT);
    m.isStable          = stable;
    m.calibrationStatus = calibrationStatus_;
    m.health            = health_.getState();
    m.faultCode         = health_.getMetrics().lastFault;
    m.faultConfirmed    = health_.getMetrics().faultConfirmed;

    lastMeasurement_ = m;
    return true;
}

bool ResistiveReedSensor::isAvailable() const {
    return config_.enabled && initialized_ &&
           health_.getState() != SensorHealthState::UNAVAILABLE &&
           health_.getState() != SensorHealthState::FAULTY;
}

void ResistiveReedSensor::setDiscrepancyActive(bool active, hal::TimeMs nowMs) {
    if (active) {
        health_.recordDiscrepancy(nowMs);
    } else {
        health_.clearDiscrepancy();
    }
    lastMeasurement_.health    = health_.getState();
    lastMeasurement_.faultCode = health_.getMetrics().lastFault;
}

bool ResistiveReedSensor::evaluateFreshness(hal::TimeMs nowMs) {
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

void ResistiveReedSensor::getDiagnostics(SensorDiagnostics& outDiag, hal::TimeMs nowMs) const {
    const SensorHealthMetrics& hm  = health_.getMetrics();
    outDiag.sensorId               = sensorId_;
    outDiag.sensorType             = SensorType::RESISTIVE_REED;
    outDiag.enabled                = config_.enabled;
    outDiag.initialized            = initialized_;
    outDiag.calibrationStatus      = calibrationStatus_;
    outDiag.health                 = hm.state;
    outDiag.activeFault            = hm.lastFault;
    outDiag.faultConfirmed         = hm.faultConfirmed;
    outDiag.source                 = sourceTag_;
    outDiag.sampleCount            = hm.successCount;
    outDiag.errorCount             = hm.failureCount;
    outDiag.lastSuccessMs          = hm.lastSuccessMs;
    outDiag.measurementAgeMs       = hm.hasEverSucceeded ? (nowMs - hm.lastSuccessMs) : 0U;
    outDiag.lastRawAdc             = lastMeasurement_.rawAdc;
    outDiag.lastFilteredValue      = lastFilteredMv_;
    outDiag.lastNormalizedLevelPct = lastMeasurement_.waterLevelPct;
}

}  // namespace sensors
}  // namespace tankview
