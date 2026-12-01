#include "SensorConsistency.h"

#include <math.h>

namespace tankview {
namespace sensors {

SensorConsistencyEvaluator::SensorConsistencyEvaluator()
    : config_{10.0f, 5.0f, 5.0f, 5000UL, 3U},
      lastReport_{ConsistencyStatus::NOT_APPLICABLE, 0U, false, false, false,
                  SensorSlot::NONE, false, 0.0f, 0U},
      consecutiveMismatches_(0U) {}

void SensorConsistencyEvaluator::configure(const ConsistencyConfig& config) {
    config_ = config;
    if (config_.continuousTolerancePct < 1.0f) {
        config_.continuousTolerancePct = 1.0f;
    }
    if (config_.confirmSamples < 1U) {
        config_.confirmSamples = 1U;
    }
}

void SensorConsistencyEvaluator::reset() {
    consecutiveMismatches_ = 0U;
    lastReport_            = {ConsistencyStatus::NOT_APPLICABLE, 0U, false, false, false,
                              SensorSlot::NONE, false, 0.0f, 0U};
}

bool SensorConsistencyEvaluator::isComparable(const SensorMeasurement* m,
                                              hal::TimeMs nowMs) const {
    if (m == nullptr || !m->measurementValid || m->category == MeasurementCategory::UNKNOWN) {
        return false;
    }
    const hal::TimeMs age = (nowMs >= m->timestampMs) ? (nowMs - m->timestampMs) : m->ageMs;
    return age <= config_.maxFreshnessAgeMs;
}

bool SensorConsistencyEvaluator::comparePair(const SensorMeasurement& a,
                                             const SensorMeasurement& b,
                                             float& outDeltaPct) const {
    outDeltaPct = 0.0f;

    // Case 1: Both continuous
    if (a.category == MeasurementCategory::CONTINUOUS &&
        b.category == MeasurementCategory::CONTINUOUS) {
        if (!a.waterLevelPct.hasValue() || !b.waterLevelPct.hasValue()) {
            return true;
        }
        outDeltaPct = fabsf(a.waterLevelPct.value - b.waterLevelPct.value);
        const float tol = config_.continuousTolerancePct +
                          a.uncertaintyPct.valueOr(0.0f) + b.uncertaintyPct.valueOr(0.0f);
        return outDeltaPct <= tol;
    }

    // Case 2: Continuous vs. Binary threshold — compare nominal continuous level against
    // binary bounded interval using binaryThresholdMarginPct (avoids double-counting uncertainty).
    if ((a.category == MeasurementCategory::CONTINUOUS &&
         b.category == MeasurementCategory::BINARY_THRESHOLD) ||
        (b.category == MeasurementCategory::CONTINUOUS &&
         a.category == MeasurementCategory::BINARY_THRESHOLD)) {
        const SensorMeasurement& cont =
            (a.category == MeasurementCategory::CONTINUOUS) ? a : b;
        const SensorMeasurement& bin =
            (a.category == MeasurementCategory::BINARY_THRESHOLD) ? a : b;
        if (!cont.waterLevelPct.hasValue() || !bin.minPossibleLevelPct.hasValue() ||
            !bin.maxPossibleLevelPct.hasValue()) {
            return true;
        }
        const float lvl    = cont.waterLevelPct.value;
        const float lo     = bin.minPossibleLevelPct.value;
        const float hi     = bin.maxPossibleLevelPct.value;
        const float margin = config_.binaryThresholdMarginPct;
        if (lvl >= (lo - margin) && lvl <= (hi + margin)) {
            outDeltaPct = 0.0f;
            return true;
        }
        outDeltaPct = (lvl < lo) ? (lo - lvl) : (lvl - hi);
        return false;
    }

    // Case 3: Interval overlap check (continuous vs discrete, discrete vs discrete,
    // discrete vs binary threshold).
    auto getBounds = [](const SensorMeasurement& m, float& lo, float& hi) -> bool {
        if (m.minPossibleLevelPct.hasValue() && m.maxPossibleLevelPct.hasValue()) {
            lo = m.minPossibleLevelPct.value;
            hi = m.maxPossibleLevelPct.value;
            return true;
        }
        if (m.waterLevelPct.hasValue()) {
            const float u = m.uncertaintyPct.valueOr(0.0f);
            lo            = m.waterLevelPct.value - u;
            hi            = m.waterLevelPct.value + u;
            return true;
        }
        return false;
    };

    float loA = 0.0f, hiA = 100.0f;
    float loB = 0.0f, hiB = 100.0f;
    if (!getBounds(a, loA, hiA) || !getBounds(b, loB, hiB)) {
        return true;
    }

    const bool involvesBinary = (a.category == MeasurementCategory::BINARY_THRESHOLD) ||
                                (b.category == MeasurementCategory::BINARY_THRESHOLD);
    const float margin = involvesBinary ? config_.binaryThresholdMarginPct
                                        : config_.discreteMarginPct;

    if ((loA - margin) <= hiB && (loB - margin) <= hiA) {
        outDeltaPct = 0.0f;
        return true;
    }

    if (loA > hiB) {
        outDeltaPct = loA - hiB;
    } else {
        outDeltaPct = loB - hiA;
    }
    return false;
}

ConsistencyReport SensorConsistencyEvaluator::evaluate(const SensorMeasurement* primary,
                                                       const SensorMeasurement* secondary,
                                                       const SensorMeasurement* threshold,
                                                       hal::TimeMs nowMs) {
    ConsistencyReport report{ConsistencyStatus::NOT_APPLICABLE, 0U, false, false, false,
                             SensorSlot::NONE, false, 0.0f, consecutiveMismatches_};

    const bool pOk = isComparable(primary, nowMs);
    const bool sOk = isComparable(secondary, nowMs);
    const bool tOk = isComparable(threshold, nowMs);

    report.comparedCount = static_cast<uint8_t>((pOk ? 1U : 0U) + (sOk ? 1U : 0U) + (tOk ? 1U : 0U));
    if (report.comparedCount < 2U) {
        consecutiveMismatches_       = 0U;
        report.consecutiveMismatches = 0U;
        lastReport_                  = report;
        return report;
    }

    float deltaPS = 0.0f, deltaPT = 0.0f, deltaST = 0.0f;
    if (pOk && sOk) {
        report.primaryVsSecondaryMismatch = !comparePair(*primary, *secondary, deltaPS);
    }
    if (pOk && tOk) {
        report.primaryVsThresholdMismatch = !comparePair(*primary, *threshold, deltaPT);
    }
    if (sOk && tOk) {
        report.secondaryVsThresholdMismatch = !comparePair(*secondary, *threshold, deltaST);
    }

    report.maxObservedDeltaPct = deltaPS;
    if (deltaPT > report.maxObservedDeltaPct) {
        report.maxObservedDeltaPct = deltaPT;
    }
    if (deltaST > report.maxObservedDeltaPct) {
        report.maxObservedDeltaPct = deltaST;
    }

    const bool anyMismatch = report.primaryVsSecondaryMismatch ||
                             report.primaryVsThresholdMismatch ||
                             report.secondaryVsThresholdMismatch;

    if (!anyMismatch) {
        consecutiveMismatches_       = 0U;
        report.consecutiveMismatches = 0U;
        report.status                = ConsistencyStatus::CONSISTENT;
        lastReport_                  = report;
        return report;
    }

    ++consecutiveMismatches_;
    report.consecutiveMismatches = consecutiveMismatches_;
    report.status = (consecutiveMismatches_ >= config_.confirmSamples)
                        ? ConsistencyStatus::DISCREPANCY_CONFIRMED
                        : ConsistencyStatus::TRANSIENT_MISMATCH;

    // Identify culprit ONLY when 3 sensors participate and 2 clearly agree against 1.
    if (pOk && sOk && tOk) {
        if (report.primaryVsSecondaryMismatch && report.primaryVsThresholdMismatch &&
            !report.secondaryVsThresholdMismatch) {
            report.suspectedCulprit = SensorSlot::PRIMARY;
        } else if (report.primaryVsSecondaryMismatch && report.secondaryVsThresholdMismatch &&
                   !report.primaryVsThresholdMismatch) {
            report.suspectedCulprit = SensorSlot::SECONDARY;
        } else if (report.primaryVsThresholdMismatch && report.secondaryVsThresholdMismatch &&
                   !report.primaryVsSecondaryMismatch) {
            report.suspectedCulprit = SensorSlot::THRESHOLD;
        } else {
            report.suspectedCulprit       = SensorSlot::NONE;
            report.unresolvedDisagreement = true;
        }
    } else {
        // With only 2 disagreeing sensors, NEVER arbitrarily declare one faulty.
        report.suspectedCulprit       = SensorSlot::NONE;
        report.unresolvedDisagreement = true;
    }

    lastReport_ = report;
    return report;
}

}  // namespace sensors
}  // namespace tankview
