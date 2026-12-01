#ifndef TANKVIEW_DIAGNOSTIC_BASELINE_H
#define TANKVIEW_DIAGNOSTIC_BASELINE_H

#include <stddef.h>
#include <stdint.h>

#include "DiagnosticTypes.h"

namespace tankview {
namespace maintenance {

// Section 8: Operating condition signature for comparable-session gating
struct SessionCompatibilitySignature {
    sensors::SensorType       sensorType;
    sensors::FloatControlMode floatMode;
    tank::TankGeometryType    tankGeometry;
    uint32_t                  configRevision;
    uint32_t                  calibrationRevision;
    float                     startThresholdPct;
    float                     stopThresholdPct;
    bool                      valid;

    bool isCompatibleWith(const SessionCompatibilitySignature& other) const;
};

// Section 9, 12 & 28: Compact dual-horizon online metric with adaptive baseline protection
// and incremental linear regression trend estimation (zero dynamic heap!).
struct ProtectedBaselineMetric {
    uint32_t count;            // Total baseline updates accepted
    uint32_t rawCount;         // Total observations seen (including down-weighted anomalies)
    double   longMean;         // Slow-adapting long-term healthy reference
    double   longM2;           // Online Welford variance accumulator
    float    shortEwma;        // Recent fast-tracking EWMA (alpha = 0.25)
    float    madEwma;          // Robust absolute deviation EWMA
    uint32_t lastUpdatedSec;
    uint32_t anomalySkipStreak;

    // Incremental linear regression over observation index x = 1..N (trend slope per observation)
    double   regN;
    double   regSumX;
    double   regSumY;
    double   regSumXX;
    double   regSumXY;

    void reset();
    // Adaptive baseline protection: anomalous values update shortEwma + trend without poisoning longMean!
    bool observe(float value, uint32_t uptimeSec, float& outZScore, float& outRelDevPct);

    float getStdDev() const;
    float getSlopePerSample() const;
    TrendDirection evaluateTrend(float minSlopeMagnitude, bool lowerIsWorse) const;
};

// Section 18: Compact 24-hour time-of-day depletion baseline (192 bytes total — disabled when unsynced)
struct TimeOfDayDepletionBaseline {
    float    hourEwmaLph[24];
    uint16_t hourSamples[24];

    void reset();
    void observe(uint8_t hourOfDay, float lph);
    bool hasBaseline(uint8_t hourOfDay) const;
    float getBaseline(uint8_t hourOfDay) const;
};

// Manages all operating baselines, readiness evaluation, and selective invalidation
class OperatingBaselineManager {
public:
    OperatingBaselineManager();

    void resetAll();
    void invalidatePumpBaselines();
    void invalidateDepletionBaselines();
    void invalidateSensorBaselines();

    // Returns true if session matches current compatible signature; segments baseline if changed!
    bool checkOrAdoptSignature(const SessionCompatibilitySignature& sig);

    BaselineReadinessState evaluatePumpReadiness(uint32_t nowUptimeSec,
                                                 bool sensorCalibrated) const;
    BaselineReadinessState evaluateDepletionReadiness(uint32_t nowUptimeSec,
                                                      bool sensorCalibrated) const;

    ProtectedBaselineMetric& fillDuration() { return fillDuration_; }
    ProtectedBaselineMetric& netFillRate() { return netFillRate_; }
    ProtectedBaselineMetric& depletionRate() { return depletionRate_; }
    ProtectedBaselineMetric& startIntervalSec() { return startIntervalSec_; }
    ProtectedBaselineMetric& sensorNoise() { return sensorNoise_; }
    ProtectedBaselineMetric& predictionAbsErrSec() { return predictionAbsErrSec_; }
    TimeOfDayDepletionBaseline& todDepletion() { return todDepletion_; }

    const ProtectedBaselineMetric& fillDuration() const { return fillDuration_; }
    const ProtectedBaselineMetric& netFillRate() const { return netFillRate_; }
    const ProtectedBaselineMetric& depletionRate() const { return depletionRate_; }
    const ProtectedBaselineMetric& startIntervalSec() const { return startIntervalSec_; }
    const ProtectedBaselineMetric& sensorNoise() const { return sensorNoise_; }
    const ProtectedBaselineMetric& predictionAbsErrSec() const { return predictionAbsErrSec_; }
    const TimeOfDayDepletionBaseline& todDepletion() const { return todDepletion_; }

    const SessionCompatibilitySignature& getSignature() const { return signature_; }
    uint32_t getSegmentCount() const { return segmentCount_; }

private:
    SessionCompatibilitySignature signature_;
    ProtectedBaselineMetric       fillDuration_;
    ProtectedBaselineMetric       netFillRate_;
    ProtectedBaselineMetric       depletionRate_;
    ProtectedBaselineMetric       startIntervalSec_;
    ProtectedBaselineMetric       sensorNoise_;
    ProtectedBaselineMetric       predictionAbsErrSec_;
    TimeOfDayDepletionBaseline    todDepletion_;
    uint32_t                      segmentCount_;
};

}  // namespace maintenance
}  // namespace tankview

#endif  // TANKVIEW_DIAGNOSTIC_BASELINE_H
