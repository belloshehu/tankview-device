#include "FillingProgressEvaluator.h"

namespace tankview {
namespace diagnostics {

FillingProgressEvaluator::FillingProgressEvaluator()
    : config_(FillingProgressConfig::createDefault()),
      tracking_(false),
      hasBaseline_(false),
      graceCompleted_(false),
      runStartMs_(0U),
      windowStartMs_(0U),
      baselineLevelPct_(0.0f),
      baselineUncertaintyPct_(0.0f),
      maxObservedLevelPct_(0.0f) {}

void FillingProgressEvaluator::reset() {
    tracking_               = false;
    hasBaseline_            = false;
    graceCompleted_         = false;
    runStartMs_             = 0U;
    windowStartMs_          = 0U;
    baselineLevelPct_       = 0.0f;
    baselineUncertaintyPct_ = 0.0f;
    maxObservedLevelPct_    = 0.0f;
}

void FillingProgressEvaluator::captureBaseline(const sensors::SensorMeasurement& m,
                                               hal::TimeMs nowMs) {
    if (!m.measurementValid) {
        return;
    }
    if (m.category == sensors::MeasurementCategory::CONTINUOUS && m.waterLevelPct.hasValue()) {
        hasBaseline_            = true;
        baselineLevelPct_       = m.waterLevelPct.value;
        baselineUncertaintyPct_ = m.uncertaintyPct.hasValue() ? m.uncertaintyPct.value : 0.0f;
        maxObservedLevelPct_    = baselineLevelPct_;
        windowStartMs_          = nowMs;
    } else if (m.category == sensors::MeasurementCategory::DISCRETE &&
               m.maxPossibleLevelPct.hasValue()) {
        hasBaseline_            = true;
        baselineLevelPct_       = m.maxPossibleLevelPct.value;
        baselineUncertaintyPct_ = m.uncertaintyPct.hasValue() ? m.uncertaintyPct.value : 0.0f;
        maxObservedLevelPct_    = baselineLevelPct_;
        windowStartMs_          = nowMs;
    }
}

FillingProgressResult FillingProgressEvaluator::evaluate(
    bool pumpRunning, hal::TimeMs nowMs, const sensors::SensorMeasurement& m,
    uint32_t maxPermittedRuntimeSec) {
    if (!pumpRunning) {
        reset();
        return FillingProgressResult::makeOk();
    }

    if (!tracking_) {
        tracking_       = true;
        hasBaseline_    = false;
        graceCompleted_ = false;
        runStartMs_     = nowMs;
        windowStartMs_  = nowMs;
        captureBaseline(m, nowMs);
    }

    const uint32_t elapsedSec = (nowMs - runStartMs_) / 1000UL;

    // Bounded filling duration check applies to ALL sensors (including float-only).
    if (maxPermittedRuntimeSec > 0UL && elapsedSec >= maxPermittedRuntimeSec) {
        return {true, fault::FaultCode::FILLING_DURATION_EXCEEDED,
                fault::FaultConfidence::CONFIRMED, 0.0f, elapsedSec, "filling_duration_exceeded"};
    }

    if (!config_.enabled || !m.measurementValid) {
        return FillingProgressResult::makeOk(0.0f, elapsedSec);
    }

    // Float-only / binary threshold installations do not compute continuous level slope.
    if (m.category == sensors::MeasurementCategory::BINARY_THRESHOLD ||
        m.category == sensors::MeasurementCategory::UNKNOWN) {
        return FillingProgressResult::makeOk(0.0f, elapsedSec);
    }

    // Respect installation-configured startup grace period (priming, pipe fill).
    if (elapsedSec < config_.startupGracePeriodSec) {
        if (!hasBaseline_) {
            captureBaseline(m, nowMs);
        }
        return FillingProgressResult::makeOk(0.0f, elapsedSec);
    }

    if (!graceCompleted_) {
        graceCompleted_ = true;
        if (!hasBaseline_) {
            captureBaseline(m, nowMs);
        } else {
            // Start observation window from end of startup grace period
            windowStartMs_ = nowMs;
        }
        return FillingProgressResult::makeOk(0.0f, elapsedSec);
    }

    if (!hasBaseline_) {
        captureBaseline(m, nowMs);
        return FillingProgressResult::makeOk(0.0f, elapsedSec);
    }

    const uint32_t windowElapsedSec = (nowMs - windowStartMs_) / 1000UL;

    // 1. Continuous level sensor (e.g. calibrated HX710B pressure sensor)
    if (m.category == sensors::MeasurementCategory::CONTINUOUS && m.waterLevelPct.hasValue()) {
        const float lvl         = m.waterLevelPct.value;
        const float curUncert   = m.uncertaintyPct.hasValue() ? m.uncertaintyPct.value : 0.0f;
        const float marginUnc   = curUncert + baselineUncertaintyPct_;
        const float deltaFrom0  = lvl - baselineLevelPct_;

        if (lvl > maxObservedLevelPct_) {
            maxObservedLevelPct_ = lvl;
        }

        // Unexpected water-level decrease while pump is commanded ON
        if ((maxObservedLevelPct_ - lvl) > (config_.unexpectedDropThresholdPct + marginUnc)) {
            return {true, fault::FaultCode::UNEXPECTED_LEVEL_DECREASE,
                    fault::FaultConfidence::PROBABLE, lvl - maxObservedLevelPct_, elapsedSec,
                    "level_dropped_while_pumping"};
        }

        if (windowElapsedSec >= config_.observationWindowSec) {
            if (deltaFrom0 <= 0.0f) {
                return {true, fault::FaultCode::WATER_LEVEL_NOT_INCREASING,
                        fault::FaultConfidence::SUSPECTED, deltaFrom0, elapsedSec,
                        "no_level_rise_in_window"};
            }
            if ((deltaFrom0 + marginUnc) < config_.minExpectedRisePct) {
                return {true, fault::FaultCode::FILLING_PROGRESS_INSUFFICIENT,
                        fault::FaultConfidence::SUSPECTED, deltaFrom0, elapsedSec,
                        "insufficient_fill_rise"};
            }
            // Progress confirmed — roll observation window forward cleanly
            baselineLevelPct_       = lvl;
            baselineUncertaintyPct_ = curUncert;
            windowStartMs_          = nowMs;
        }
        return FillingProgressResult::makeOk(deltaFrom0, elapsedSec);
    }

    // 2. Discrete step sensor (resistive reed ladder): respect step resolution & step timeout
    if (m.category == sensors::MeasurementCategory::DISCRETE &&
        m.maxPossibleLevelPct.hasValue()) {
        const float upperPct = m.maxPossibleLevelPct.value;
        const float delta    = upperPct - baselineLevelPct_;

        if (delta < -0.5f) {
            return {true, fault::FaultCode::UNEXPECTED_LEVEL_DECREASE,
                    fault::FaultConfidence::PROBABLE, delta, elapsedSec,
                    "reed_step_dropped_while_pumping"};
        }
        if (delta > 0.5f) {
            // Reached next measurable reed step — reset step timer
            baselineLevelPct_    = upperPct;
            maxObservedLevelPct_ = upperPct;
            windowStartMs_       = nowMs;
            return FillingProgressResult::makeOk(delta, elapsedSec);
        }
        if (windowElapsedSec >= config_.reedStepTimeoutSec) {
            return {true, fault::FaultCode::WATER_LEVEL_NOT_INCREASING,
                    fault::FaultConfidence::SUSPECTED, 0.0f, elapsedSec, "reed_step_timeout"};
        }
        return FillingProgressResult::makeOk(0.0f, elapsedSec);
    }

    return FillingProgressResult::makeOk(0.0f, elapsedSec);
}

}  // namespace diagnostics
}  // namespace tankview
