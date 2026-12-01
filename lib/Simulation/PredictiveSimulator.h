#ifndef TANKVIEW_PREDICTIVE_SIMULATOR_H
#define TANKVIEW_PREDICTIVE_SIMULATOR_H

#include <stdint.h>

#include "HistoricalPayloads.h"
#include "PredictionEngine.h"

namespace tankview {
namespace sim {

enum class PredictiveScenario : uint8_t {
    NORMAL_FLOAT_CYCLES = 0,
    NORMAL_PRESSURE_CYCLES,
    NORMAL_REED_CYCLES,
    VARIABLE_FILL_RATE,
    MORNING_EVENING_PEAKS,
    SIMULTANEOUS_FILL_AND_DRAW,
    PUMP_DEGRADATION,
    OUTLIER_SESSIONS,
    MODEL_DRIFT_SHIFT,
    SENSOR_FAILURE_AND_RECOVERY
};

struct SimulationMetricsReport {
    uint32_t sessionsGenerated;
    uint32_t observationsGenerated;
    float    durationMaeSec;
    float    durationRmseSec;
    float    durationNormalizedMaePct;
    float    durationIntervalCoveragePct;
    float    learnedFillRateLpm;
    float    learnedDepletionLph;
    bool     anomalyFlagged;
    bool     modelReady;
};

// Deterministic seeded synthetic dataset & scenario generator (Phase 7 Section 34).
// All generated records are explicitly tagged DataQuality::SIMULATED so they can NEVER
// contaminate production learning models.
class PredictiveSimulator {
public:
    explicit PredictiveSimulator(uint32_t seed = 0x54563237UL);

    void reseed(uint32_t seed) { rngState_ = (seed == 0UL) ? 1UL : seed; }

    storage::PersistedPumpSession makeSimulatedSession(
        uint32_t sessionId, sensors::SensorType sensorType, uint32_t durationSec,
        float startPct, float endPct, float volumeDeltaLiters, uint32_t cfgRev, uint32_t calRev,
        bool normal = true, bool isReedInterval = false);

    storage::PersistedConsumptionObservation makeSimulatedConsumption(
        sensors::SensorType sensorType, uint32_t durationSec, float startPct, float endPct,
        float volDropLiters, bool floatIntervalOnly = false);

    // Runs a complete deterministic scenario against an isolated simulation PredictionEngine
    // and returns honest chronological walk-forward metrics.
    SimulationMetricsReport runScenario(PredictiveScenario scenario,
                                        prediction::PredictionEngine& simEngine,
                                        uint32_t cycleCount = 14U);

private:
    float nextUniformSigned();  // Deterministic [-1.0, +1.0]

    uint32_t rngState_;
};

}  // namespace sim
}  // namespace tankview

#endif  // TANKVIEW_PREDICTIVE_SIMULATOR_H
