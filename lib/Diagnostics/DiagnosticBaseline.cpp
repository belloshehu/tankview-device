#include "feature_config.h"
#if ENABLE_EXTENDED_DIAGNOSTICS

#include "DiagnosticBaseline.h"

#include <math.h>
#include <string.h>

namespace tankview {
namespace maintenance {

bool SessionCompatibilitySignature::isCompatibleWith(
    const SessionCompatibilitySignature& other) const {
    if (!valid || !other.valid) {
        return false;
    }
    if (sensorType != other.sensorType || tankGeometry != other.tankGeometry ||
        configRevision != other.configRevision ||
        calibrationRevision != other.calibrationRevision) {
        return false;
    }
    if (sensorType == sensors::SensorType::FLOAT_SWITCH && floatMode != other.floatMode) {
        return false;
    }
    // Threshold changes > 5% fundamentally alter expected fill duration -> segment baseline!
    if (fabsf(startThresholdPct - other.startThresholdPct) > 5.0f ||
        fabsf(stopThresholdPct - other.stopThresholdPct) > 5.0f) {
        return false;
    }
    return true;
}

void ProtectedBaselineMetric::reset() {
    memset(this, 0, sizeof(*this));
}

float ProtectedBaselineMetric::getStdDev() const {
    if (count < 2UL) {
        return 0.0f;
    }
    const double var = longM2 / static_cast<double>(count - 1UL);
    return (var > 0.0) ? static_cast<float>(sqrt(var)) : 0.0f;
}

bool ProtectedBaselineMetric::observe(float value, uint32_t uptimeSec, float& outZScore,
                                      float& outRelDevPct) {
    outZScore    = 0.0f;
    outRelDevPct = 0.0f;
    ++rawCount;
    lastUpdatedSec = uptimeSec;

    // Update incremental linear regression (tracks true deterioration even when baseline is protected!)
    regN += 1.0;
    regSumX += regN;
    regSumY += static_cast<double>(value);
    regSumXX += regN * regN;
    regSumXY += regN * static_cast<double>(value);

    if (count == 0UL) {
        count     = 1UL;
        longMean  = static_cast<double>(value);
        longM2    = 0.0;
        shortEwma = value;
        madEwma   = fabsf(value) * 0.05f;
        return false;
    }

    const float base = static_cast<float>(longMean);
    const float diff = value - base;
    if (fabsf(base) > 1e-4f) {
        outRelDevPct = (diff / base) * 100.0f;
    }

    // Robust scale combines Welford stdDev and MAD floor (prevents division-by-near-zero false alarms!)
    const float sd    = getStdDev();
    const float floor = fabsf(base) * 0.06f + 0.05f;
    float       scale = (sd > madEwma * 1.4826f) ? sd : (madEwma * 1.4826f);
    if (scale < floor) {
        scale = floor;
    }
    outZScore = diff / scale;

    // Fast EWMA always reflects current observed behaviour
    shortEwma = 0.25f * value + 0.75f * shortEwma;

    // Adaptive baseline protection (Section 28):
    // Once established (>= 5 samples), anomalous sessions (|z| > 2.5 or |relDev| > 25%)
    // are NOT absorbed into longMean so developing faults stay visible!
    const bool established = (count >= app_config::DIAG_MIN_LEARNING_SESSIONS);
    const bool anomalous   = established && (fabsf(outZScore) > 2.5f || fabsf(outRelDevPct) > 25.0f);

    if (anomalous) {
        ++anomalySkipStreak;
        // Avoid permanently freezing learning if a genuine non-fault shift lasts > 20 sessions
        // without maintenance segmentation, still cap adaptation weight at 2%.
        if (anomalySkipStreak > 20UL) {
            longMean = 0.98 * longMean + 0.02 * static_cast<double>(value);
        }
        return true;
    }

    anomalySkipStreak = 0UL;
    if (count < 30UL) {
        // Welford online mean + variance during baseline formation
        ++count;
        const double delta  = static_cast<double>(value) - longMean;
        longMean           += delta / static_cast<double>(count);
        const double delta2 = static_cast<double>(value) - longMean;
        longM2             += delta * delta2;
    } else {
        // Slow EWMA adaptation (alpha = 0.05) keeps long-term baseline stable yet responsive
        ++count;
        longMean = 0.95 * longMean + 0.05 * static_cast<double>(value);
    }
    madEwma = 0.15f * fabsf(diff) + 0.85f * madEwma;
    return false;
}

float ProtectedBaselineMetric::getSlopePerSample() const {
    if (regN < 5.0) {
        return 0.0f;
    }
    const double denom = (regN * regSumXX) - (regSumX * regSumX);
    if (fabs(denom) < 1e-9) {
        return 0.0f;
    }
    return static_cast<float>(((regN * regSumXY) - (regSumX * regSumY)) / denom);
}

TrendDirection ProtectedBaselineMetric::evaluateTrend(float minSlopeMagnitude,
                                                      bool lowerIsWorse) const {
    if (regN < static_cast<double>(app_config::DIAG_MIN_LEARNING_SESSIONS + 1U)) {
        return TrendDirection::TREND_INSUFFICIENT;
    }
    const float slope = getSlopePerSample();
    if (fabsf(slope) < minSlopeMagnitude) {
        return TrendDirection::TREND_STABLE;
    }
    if (lowerIsWorse) {
        return (slope < 0.0f) ? TrendDirection::TREND_DETERIORATING
                              : TrendDirection::TREND_IMPROVING;
    }
    return (slope > 0.0f) ? TrendDirection::TREND_DETERIORATING : TrendDirection::TREND_IMPROVING;
}

void TimeOfDayDepletionBaseline::reset() {
    memset(this, 0, sizeof(*this));
}

void TimeOfDayDepletionBaseline::observe(uint8_t hourOfDay, float lph) {
    if (hourOfDay >= 24U || lph < 0.0f) {
        return;
    }
    if (hourSamples[hourOfDay] == 0U) {
        hourEwmaLph[hourOfDay] = lph;
    } else if (hasBaseline(hourOfDay) && hourEwmaLph[hourOfDay] > 0.1f &&
               lph > (hourEwmaLph[hourOfDay] * 2.0f)) {
        // Adaptive baseline protection: do not poison an established hourly bucket with anomalies
        return;
    } else {
        hourEwmaLph[hourOfDay] = 0.20f * lph + 0.80f * hourEwmaLph[hourOfDay];
    }
    if (hourSamples[hourOfDay] < 65000U) {
        ++hourSamples[hourOfDay];
    }
}

bool TimeOfDayDepletionBaseline::hasBaseline(uint8_t hourOfDay) const {
    return (hourOfDay < 24U) && (hourSamples[hourOfDay] >= 3U);
}

float TimeOfDayDepletionBaseline::getBaseline(uint8_t hourOfDay) const {
    return (hourOfDay < 24U) ? hourEwmaLph[hourOfDay] : 0.0f;
}

OperatingBaselineManager::OperatingBaselineManager() : segmentCount_(0UL) {
    resetAll();
}

void OperatingBaselineManager::resetAll() {
    memset(&signature_, 0, sizeof(signature_));
    fillDuration_.reset();
    netFillRate_.reset();
    depletionRate_.reset();
    startIntervalSec_.reset();
    sensorNoise_.reset();
    predictionAbsErrSec_.reset();
    todDepletion_.reset();
}

void OperatingBaselineManager::invalidatePumpBaselines() {
    fillDuration_.reset();
    netFillRate_.reset();
    startIntervalSec_.reset();
    ++segmentCount_;
}

void OperatingBaselineManager::invalidateDepletionBaselines() {
    depletionRate_.reset();
    todDepletion_.reset();
    ++segmentCount_;
}

void OperatingBaselineManager::invalidateSensorBaselines() {
    sensorNoise_.reset();
    ++segmentCount_;
}

bool OperatingBaselineManager::checkOrAdoptSignature(const SessionCompatibilitySignature& sig) {
    if (!sig.valid) {
        return false;
    }
    if (!signature_.valid) {
        signature_ = sig;
        return true;
    }
    if (signature_.isCompatibleWith(sig)) {
        signature_.configRevision = sig.configRevision;
        return true;
    }
    // Incompatible change (sensor, calibration, tank geometry, or >5% threshold shift)
    // Segment pump & sensor baselines selectively while keeping compatible history!
    const bool tankChanged = (signature_.tankGeometry != sig.tankGeometry);
    signature_             = sig;
    invalidatePumpBaselines();
    invalidateSensorBaselines();
    if (tankChanged) {
        invalidateDepletionBaselines();
    }
    return false;
}

BaselineReadinessState OperatingBaselineManager::evaluatePumpReadiness(
    uint32_t nowUptimeSec, bool sensorCalibrated) const {
    if (!signature_.valid || fillDuration_.count == 0UL) {
        return BaselineReadinessState::BSTATE_UNTRAINED;
    }
    if (!sensorCalibrated && signature_.sensorType != sensors::SensorType::FLOAT_SWITCH) {
        return BaselineReadinessState::BSTATE_DEGRADED;
    }
    if (fillDuration_.count < 2UL) {
        return BaselineReadinessState::BSTATE_COLLECTING_DATA;
    }
    if (fillDuration_.count < app_config::DIAG_MIN_LEARNING_SESSIONS) {
        return BaselineReadinessState::BSTATE_LEARNING;
    }
    // Stale if no baseline update in 14 days (1,209,600 s)
    if (nowUptimeSec > fillDuration_.lastUpdatedSec &&
        (nowUptimeSec - fillDuration_.lastUpdatedSec) > 1209600UL) {
        return BaselineReadinessState::BSTATE_STALE;
    }
    return BaselineReadinessState::BSTATE_READY;
}

BaselineReadinessState OperatingBaselineManager::evaluateDepletionReadiness(
    uint32_t nowUptimeSec, bool sensorCalibrated) const {
    if (depletionRate_.count == 0UL) {
        return BaselineReadinessState::BSTATE_UNTRAINED;
    }
    if (!sensorCalibrated && signature_.sensorType != sensors::SensorType::FLOAT_SWITCH) {
        return BaselineReadinessState::BSTATE_DEGRADED;
    }
    if (depletionRate_.count < 2UL) {
        return BaselineReadinessState::BSTATE_COLLECTING_DATA;
    }
    if (depletionRate_.count < app_config::DIAG_MIN_LEARNING_SESSIONS) {
        return BaselineReadinessState::BSTATE_LEARNING;
    }
    if (nowUptimeSec > depletionRate_.lastUpdatedSec &&
        (nowUptimeSec - depletionRate_.lastUpdatedSec) > 1209600UL) {
        return BaselineReadinessState::BSTATE_STALE;
    }
    return BaselineReadinessState::BSTATE_READY;
}

}  // namespace maintenance
}  // namespace tankview

#endif  // ENABLE_EXTENDED_DIAGNOSTICS
