#ifndef TANKVIEW_SENSOR_CONSISTENCY_H
#define TANKVIEW_SENSOR_CONSISTENCY_H

#include <stdint.h>

#include "HalTypes.h"
#include "SensorMeasurement.h"

namespace tankview {
namespace sensors {

enum class ConsistencyStatus : uint8_t {
    NOT_APPLICABLE = 0,  // Fewer than 2 fresh valid sensors available
    CONSISTENT,          // All fresh sensors agree within resolution-aware tolerances
    TRANSIENT_MISMATCH,  // Disagreement seen, awaiting persistence confirmation
    DISCREPANCY_CONFIRMED
};

struct ConsistencyConfig {
    float       continuousTolerancePct;   // Max delta between two continuous sensors (default 10%)
    float       discreteMarginPct;        // Extra tolerance outside discrete step interval (default 5%)
    float       binaryThresholdMarginPct; // Hysteresis band around float threshold (default 5%)
    hal::TimeMs maxFreshnessAgeMs;        // Only compare measurements younger than this
    uint8_t     confirmSamples;           // Consecutive mismatches before latching discrepancy
};

struct ConsistencyReport {
    ConsistencyStatus status;
    uint8_t           comparedCount;
    bool              primaryVsSecondaryMismatch;
    bool              primaryVsThresholdMismatch;
    bool              secondaryVsThresholdMismatch;
    SensorSlot        suspectedCulprit;  // NONE when unresolved (e.g., 2 sensors disagree)
    bool              unresolvedDisagreement;
    float             maxObservedDeltaPct;
    uint32_t          consecutiveMismatches;
};

// Multi-resolution sensor consistency evaluator.
// Never blindly averages different sensor types and never condemns a sensor on a 2-way tie.
class SensorConsistencyEvaluator {
public:
    SensorConsistencyEvaluator();

    void configure(const ConsistencyConfig& config);
    void reset();

    ConsistencyReport evaluate(const SensorMeasurement* primary,
                               const SensorMeasurement* secondary,
                               const SensorMeasurement* threshold,
                               hal::TimeMs nowMs);

    const ConsistencyReport& getLastReport() const { return lastReport_; }

private:
    bool isComparable(const SensorMeasurement* m, hal::TimeMs nowMs) const;
    bool comparePair(const SensorMeasurement& a, const SensorMeasurement& b,
                     float& outDeltaPct) const;

    ConsistencyConfig config_;
    ConsistencyReport lastReport_;
    uint32_t          consecutiveMismatches_;
};

}  // namespace sensors
}  // namespace tankview

#endif  // TANKVIEW_SENSOR_CONSISTENCY_H
