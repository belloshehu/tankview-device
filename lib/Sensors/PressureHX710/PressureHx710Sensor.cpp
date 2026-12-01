#include "PressureHX710/PressureHx710Sensor.h"

#include <math.h>

namespace tankview {
namespace sensors {

PressureHx710Sensor::PressureHx710Sensor(uint8_t sensorId, hal::IHx710Bus& bus,
                                         const hal::IClock& clock, MeasurementSource sourceTag)
    : sensorId_(sensorId),
      bus_(bus),
      clock_(clock),
      sourceTag_(sourceTag),
      config_(PressureHx710Config::createDefaultDisabled()),
      tankModel_(nullptr),
      health_(),
      calibrationStatus_(CalibrationStatus::UNCONFIGURED),
      lastMeasurement_(SensorMeasurement::createUnknown(sensorId, SensorType::PRESSURE_HX710)),
      rawMedian_(5U),
      pressureEwma_(0.30f),
      noiseWindow_(6U),
      stability_(120.0f, 3U),
      initialized_(false),
      hasPolled_(false),
      lastSampleMs_(0U),
      lastReadySeenMs_(0U),
      hasPrevPressure_(false),
      prevPressurePa_(0.0f),
      prevPressureMs_(0U),
      consecutiveSlowDrops_(0U),
      dropAccumulatedPa_(0.0f),
      lastFilteredPressurePa_(OptionalFloat::none()) {}

void PressureHx710Sensor::evaluateCalibrationStatus() {
    if (!config_.enabled) {
        calibrationStatus_ = CalibrationStatus::UNCONFIGURED;
        health_.reset(SensorHealthState::UNCONFIGURED);
        return;
    }
    if (!config_.calibration.calibrated) {
        calibrationStatus_ = CalibrationStatus::UNCALIBRATED;
    } else if (config_.calibration.isValid()) {
        calibrationStatus_ = CalibrationStatus::CALIBRATED;
    } else {
        calibrationStatus_ = CalibrationStatus::INVALID_CALIBRATION;
    }
    health_.setCalibrationStatus(calibrationStatus_);
}

bool PressureHx710Sensor::configure(const PressureHx710Config& config) {
    config_      = config;
    initialized_ = false;
    hasPolled_   = false;
    hasPrevPressure_      = false;
    consecutiveSlowDrops_ = 0U;
    dropAccumulatedPa_    = 0.0f;

    rawMedian_.setWindowSize(config_.medianWindow == 0U ? 3U : config_.medianWindow);
    pressureEwma_.setAlpha(config_.ewmaAlpha);
    noiseWindow_.reset();
    stability_.configure(config_.stabilityTolerancePa, 3U);

    if (!config_.enabled) {
        calibrationStatus_ = CalibrationStatus::UNCONFIGURED;
        health_.reset(SensorHealthState::UNCONFIGURED);
        lastMeasurement_ = SensorMeasurement::createUnknown(sensorId_, SensorType::PRESSURE_HX710);
        return true;
    }

    if (config_.doutPin < 0 || config_.sckPin < 0 || config_.doutPin == config_.sckPin ||
        config_.sampleIntervalMs == 0U || config_.dataReadyTimeoutMs == 0U) {
        calibrationStatus_ = CalibrationStatus::INVALID_CALIBRATION;
        health_.recordFailure(clock_.millis(), SensorFaultCode::INVALID_CONFIGURATION, false, true);
        return false;
    }

    health_.reset(SensorHealthState::INITIALIZING);
    evaluateCalibrationStatus();
    lastMeasurement_                   = SensorMeasurement::createUnknown(sensorId_, SensorType::PRESSURE_HX710);
    lastMeasurement_.calibrationStatus = calibrationStatus_;
    lastMeasurement_.health            = health_.getState();
    lastMeasurement_.faultCode         = health_.getMetrics().lastFault;
    return true;
}

bool PressureHx710Sensor::setCalibration(const calibration::PressureCalibrationData& cal) {
    config_.calibration   = cal;
    hasPrevPressure_      = false;
    consecutiveSlowDrops_ = 0U;
    dropAccumulatedPa_    = 0.0f;
    pressureEwma_.reset();
    noiseWindow_.reset();
    stability_.reset();
    evaluateCalibrationStatus();
    return calibrationStatus_ == CalibrationStatus::CALIBRATED;
}

bool PressureHx710Sensor::init() {
    if (!config_.enabled) {
        initialized_ = false;
        return false;
    }
    const hal::HalStatus st = bus_.init(config_.doutPin, config_.sckPin);
    if (st != hal::HalStatus::OK) {
        initialized_ = false;
        health_.setUnavailable(SensorFaultCode::COMM_FAILURE);
        lastMeasurement_.health    = health_.getState();
        lastMeasurement_.faultCode = SensorFaultCode::COMM_FAILURE;
        return false;
    }

    rawMedian_.reset();
    pressureEwma_.reset();
    noiseWindow_.reset();
    stability_.reset();
    hasPolled_            = false;
    hasPrevPressure_      = false;
    consecutiveSlowDrops_ = 0U;
    dropAccumulatedPa_    = 0.0f;
    lastReadySeenMs_      = clock_.millis();
    initialized_          = true;
    evaluateCalibrationStatus();
    return true;
}

void PressureHx710Sensor::recordFailureSample(hal::TimeMs nowMs, SensorFaultCode fault,
                                              bool isCommError, OptionalInt32 rawAdc,
                                              OptionalFloat pressurePa) {
    health_.recordFailure(nowMs, fault, isCommError, false);
    SensorMeasurement m = SensorMeasurement::createUnknown(sensorId_, SensorType::PRESSURE_HX710);
    m.source            = sourceTag_;
    m.rawAdc            = rawAdc;
    m.pressurePa        = pressurePa;
    m.timestampMs       = nowMs;
    m.ageMs             = health_.getMetrics().measurementAgeMs;
    m.measurementValid  = false;
    m.isStable          = false;
    m.calibrationStatus = calibrationStatus_;
    m.health            = health_.getState();
    m.faultCode         = fault;
    m.faultConfirmed    = health_.getMetrics().faultConfirmed;
    lastMeasurement_    = m;
}

bool PressureHx710Sensor::poll(hal::TimeMs nowMs) {
    if (!config_.enabled || !initialized_) {
        return false;
    }
    if (hasPolled_ && (nowMs - lastSampleMs_) < config_.sampleIntervalMs) {
        return false;
    }

    // Non-blocking data-ready check: NEVER busy-wait for HX710B DOUT.
    if (!bus_.isDataReady()) {
        if ((nowMs - lastReadySeenMs_) >= config_.dataReadyTimeoutMs) {
            lastSampleMs_ = nowMs;
            hasPolled_    = true;
            recordFailureSample(nowMs, SensorFaultCode::DATA_READY_TIMEOUT, true,
                                OptionalInt32::none(), OptionalFloat::none());
            return true;
        }
        return false;
    }

    lastReadySeenMs_ = nowMs;
    lastSampleMs_    = nowMs;
    hasPolled_       = true;

    int32_t rawSigned24 = 0;
    const hal::HalStatus st = bus_.readRaw24(config_.hx710bMode, rawSigned24);
    if (st != hal::HalStatus::OK) {
        recordFailureSample(nowMs, SensorFaultCode::COMM_FAILURE, true,
                            OptionalInt32::none(), OptionalFloat::none());
        return true;
    }

    // Check 24-bit signed ADC saturation (open/short bridge or stuck DOUT rail)
    if (rawSigned24 <= kAdc24Min) {
        recordFailureSample(nowMs, SensorFaultCode::ADC_SATURATED_LOW, false,
                            OptionalInt32::some(rawSigned24), OptionalFloat::none());
        return true;
    }
    if (rawSigned24 >= kAdc24Max) {
        recordFailureSample(nowMs, SensorFaultCode::ADC_SATURATED_HIGH, false,
                            OptionalInt32::some(rawSigned24), OptionalFloat::none());
        return true;
    }

    const int32_t medRaw = rawMedian_.push(rawSigned24);

    // If uncalibrated or invalid calibration: expose raw 24-bit ADC and warn CALIBRATION_REQUIRED.
    if (calibrationStatus_ != CalibrationStatus::CALIBRATED) {
        SensorMeasurement m = SensorMeasurement::createUnknown(sensorId_, SensorType::PRESSURE_HX710);
        m.source            = sourceTag_;
        m.rawAdc            = OptionalInt32::some(medRaw);
        m.timestampMs       = nowMs;
        m.ageMs             = 0U;
        m.measurementValid  = false;
        m.isStable          = false;
        m.calibrationStatus = calibrationStatus_;
        m.health            = SensorHealthState::CALIBRATION_REQUIRED;
        m.faultCode         = (calibrationStatus_ == CalibrationStatus::INVALID_CALIBRATION)
                                  ? SensorFaultCode::CALIBRATION_INVALID
                                  : SensorFaultCode::CALIBRATION_MISSING;
        m.faultConfirmed    = (calibrationStatus_ == CalibrationStatus::INVALID_CALIBRATION);
        lastMeasurement_    = m;
        return true;
    }

    const OptionalFloat rawPa = config_.calibration.rawToPressurePa(static_cast<float>(medRaw));
    if (!rawPa.hasValue()) {
        recordFailureSample(nowMs, SensorFaultCode::CALIBRATION_INVALID, false,
                            OptionalInt32::some(medRaw), OptionalFloat::none());
        return true;
    }

    // Do NOT silently clamp out-of-range pressures into valid water levels!
    if (!config_.calibration.isPressureInSafeRange(rawPa.value)) {
        recordFailureSample(nowMs, SensorFaultCode::OUT_OF_RANGE, false,
                            OptionalInt32::some(medRaw), rawPa);
        return true;
    }

    noiseWindow_.push(rawPa.value);
    const float filteredPa = pressureEwma_.update(rawPa.value);
    const float noisePa    = noiseWindow_.peakToPeak();
    const bool  stable     = stability_.update(filteredPa);
    lastFilteredPressurePa_ = OptionalFloat::some(filteredPa);

    if (noiseWindow_.getCount() >= 3U && noisePa > config_.maxNoiseSpreadPa) {
        recordFailureSample(nowMs, SensorFaultCode::EXCESSIVE_NOISE, false,
                            OptionalInt32::some(medRaw), OptionalFloat::some(filteredPa));
        return true;
    }

    // Check implausible instantaneous pressure jump (dP/dt) and sustained slow pneumatic leak
    bool suspectedLeak = false;
    if (hasPrevPressure_ && nowMs > prevPressureMs_) {
        const float dtSec = static_cast<float>(nowMs - prevPressureMs_) / 1000.0f;
        const float dP    = filteredPa - prevPressurePa_;
        const float rate  = fabsf(dP) / dtSec;

        if (dtSec >= 0.05f && rate > config_.maxPlausibleRatePaPerSec) {
            recordFailureSample(nowMs, SensorFaultCode::IMPLAUSIBLE_RATE, false,
                                OptionalInt32::some(medRaw), OptionalFloat::some(filteredPa));
            prevPressurePa_ = filteredPa;
            prevPressureMs_ = nowMs;
            return true;
        }

        // Sustained slow negative pressure decay may indicate a trapped-air tube leak.
        // Marked strictly as SUSPECT (faultConfirmed = false), never a hard confirmed fault alone.
        if (dP < -1.0f && rate < (config_.maxPlausibleRatePaPerSec * 0.1f)) {
            ++consecutiveSlowDrops_;
            dropAccumulatedPa_ += (-dP);
            if (consecutiveSlowDrops_ >= config_.leakSuspectSamples &&
                dropAccumulatedPa_ >= config_.leakSuspectDropPa) {
                suspectedLeak = true;
            }
        } else {
            consecutiveSlowDrops_ = 0U;
            dropAccumulatedPa_    = 0.0f;
        }
    }
    prevPressurePa_  = filteredPa;
    prevPressureMs_  = nowMs;
    hasPrevPressure_ = true;

    const OptionalFloat depthMeters = config_.calibration.pressureToDepthMeters(filteredPa);
    if (!depthMeters.hasValue()) {
        recordFailureSample(nowMs, SensorFaultCode::OUT_OF_RANGE, false,
                            OptionalInt32::some(medRaw), OptionalFloat::some(filteredPa));
        return true;
    }

    health_.recordSuccess(nowMs, stable, false, SensorFaultCode::NONE);
    if (suspectedLeak) {
        health_.recordSuspect(nowMs, SensorFaultCode::SUSPECTED_PNEUMATIC_LEAK);
    }

    SensorMeasurement m = SensorMeasurement::createUnknown(sensorId_, SensorType::PRESSURE_HX710);
    m.category          = MeasurementCategory::CONTINUOUS;
    m.source            = sourceTag_;
    m.rawAdc            = OptionalInt32::some(medRaw);
    m.pressurePa        = OptionalFloat::some(filteredPa);
    m.waterDepthMeters  = depthMeters;

    if (tankModel_ != nullptr && tankModel_->isConfigured()) {
        m.waterLevelPct     = tankModel_->computeDepthPercent(depthMeters.value);
        m.waterVolumeLiters = tankModel_->computeVolumeLiters(depthMeters.value);

        // Compute uncertainty band from observed pressure noise + baseline 1.5% sensor margin.
        const float fullSpanPa = tankModel_->getConfig().heightMeters *
                                 config_.calibration.waterDensityKgM3 *
                                 config_.calibration.gravityMs2;
        const float noisePct   = (fullSpanPa > 1.0f) ? ((noisePa / fullSpanPa) * 50.0f) : 2.0f;
        const float uncPct     = (noisePct < 1.5f) ? 1.5f : (noisePct > 25.0f ? 25.0f : noisePct);
        m.uncertaintyPct       = OptionalFloat::some(uncPct);

        if (m.waterLevelPct.hasValue()) {
            const float lo = m.waterLevelPct.value - uncPct;
            const float hi = m.waterLevelPct.value + uncPct;
            m.minPossibleLevelPct = OptionalFloat::some(lo < 0.0f ? 0.0f : lo);
            m.maxPossibleLevelPct = OptionalFloat::some(hi > 100.0f ? 100.0f : hi);
        }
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

bool PressureHx710Sensor::isAvailable() const {
    return config_.enabled && initialized_ &&
           health_.getState() != SensorHealthState::UNAVAILABLE &&
           health_.getState() != SensorHealthState::FAULTY;
}

void PressureHx710Sensor::setDiscrepancyActive(bool active, hal::TimeMs nowMs) {
    if (active) {
        health_.recordDiscrepancy(nowMs);
    } else {
        health_.clearDiscrepancy();
    }
    lastMeasurement_.health    = health_.getState();
    lastMeasurement_.faultCode = health_.getMetrics().lastFault;
}

bool PressureHx710Sensor::evaluateFreshness(hal::TimeMs nowMs) {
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

void PressureHx710Sensor::getDiagnostics(SensorDiagnostics& outDiag, hal::TimeMs nowMs) const {
    const SensorHealthMetrics& hm  = health_.getMetrics();
    outDiag.sensorId               = sensorId_;
    outDiag.sensorType             = SensorType::PRESSURE_HX710;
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
    outDiag.lastFilteredValue      = lastFilteredPressurePa_;
    outDiag.lastNormalizedLevelPct = lastMeasurement_.waterLevelPct;
}

}  // namespace sensors
}  // namespace tankview
