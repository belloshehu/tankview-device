#include "PredictiveSimulator.h"

#include <math.h>

namespace tankview {
namespace sim {

PredictiveSimulator::PredictiveSimulator(uint32_t seed)
    : rngState_(seed == 0UL ? 1UL : seed) {}

float PredictiveSimulator::nextUniformSigned() {
    // Deterministic Xorshift32 PRNG
    uint32_t x = rngState_;
    x ^= (x << 13);
    x ^= (x >> 17);
    x ^= (x << 5);
    rngState_ = x;
    const float u = static_cast<float>(x & 0x00FFFFFFUL) / static_cast<float>(0x00FFFFFFUL);
    return (2.0f * u) - 1.0f;
}

storage::PersistedPumpSession PredictiveSimulator::makeSimulatedSession(
    uint32_t sessionId, sensors::SensorType sensorType, uint32_t durationSec, float startPct,
    float endPct, float volumeDeltaLiters, uint32_t cfgRev, uint32_t calRev, bool normal,
    bool isReedInterval) {
    storage::PersistedPumpSession s{};
    s.sessionId               = sessionId;
    s.bootId                  = 1U;
    s.monotonicDurationSec    = durationSec;
    s.durationKnown           = true;
    s.operatingMode           = pump::PumpMode::AUTOMATIC;
    s.configuredPrimarySensor = sensorType;
    s.activeMeasurementSource = sensorType;
    s.configRevision          = cfgRev;
    s.calibrationRevision     = calRev;
    s.startReason             = pump::PumpTransitionReason::AUTO_DEMAND_DETECTED;
    s.stopReason              = normal
                                    ? ((sensorType == sensors::SensorType::FLOAT_SWITCH)
                                           ? pump::PumpStopReason::FLOAT_SWITCH_STOP
                                           : pump::PumpStopReason::TARGET_LEVEL_REACHED)
                                    : pump::PumpStopReason::MAXIMUM_RUNTIME_REACHED;
    s.sensorHealthStart       = sensors::SensorHealthState::HEALTHY;
    s.sensorHealthStop        = sensors::SensorHealthState::HEALTHY;
    s.normalCompletion        = normal;
    s.interrupted             = !normal;
    s.dataQuality             = storage::DataQuality::SIMULATED;  // Strictly isolated!
    s.timingLearningEligible  = normal;

    if (sensorType != sensors::SensorType::FLOAT_SWITCH) {
        s.startLevelPct              = OptionalFloat::some(startPct);
        s.endLevelPct                = OptionalFloat::some(endPct);
        s.estimatedVolumeDeltaLiters = OptionalFloat::some(volumeDeltaLiters);
        s.volumetricLearningEligible = normal;
        if (isReedInterval) {
            s.startMinBoundPct = OptionalFloat::some(fmaxf(0.0f, startPct - 5.0f));
            s.startMaxBoundPct = OptionalFloat::some(fminf(100.0f, startPct + 5.0f));
            s.endMinBoundPct   = OptionalFloat::some(fmaxf(0.0f, endPct - 5.0f));
            s.endMaxBoundPct   = OptionalFloat::some(fminf(100.0f, endPct + 5.0f));
        }
    }
    return s;
}

storage::PersistedConsumptionObservation PredictiveSimulator::makeSimulatedConsumption(
    sensors::SensorType sensorType, uint32_t durationSec, float startPct, float endPct,
    float volDropLiters, bool floatIntervalOnly) {
    storage::PersistedConsumptionObservation o{};
    o.sensorType             = sensorType;
    o.observationDurationSec = durationSec;
    o.sensorHealth           = sensors::SensorHealthState::HEALTHY;
    o.pumpFeedback           = diagnostics::PumpFeedbackState::NOT_AVAILABLE;
    o.floatIntervalOnly      = floatIntervalOnly;
    if (!floatIntervalOnly) {
        o.startLevelPct                    = OptionalFloat::some(startPct);
        o.endLevelPct                      = OptionalFloat::some(endPct);
        o.observedNetVolumeReductionLiters = OptionalFloat::some(volDropLiters);
        o.uncertaintyPct                   = OptionalFloat::some(2.5f);
    }
    return o;
}

SimulationMetricsReport PredictiveSimulator::runScenario(PredictiveScenario scenario,
                                                         prediction::PredictionEngine& simEngine,
                                                         uint32_t cycleCount) {
    SimulationMetricsReport rep{};
    const uint32_t cfgRev = 1U;
    const uint32_t calRev = 1U;

    for (uint32_t i = 0U; i < cycleCount; ++i) {
        const float noise = nextUniformSigned();
        if (scenario == PredictiveScenario::NORMAL_FLOAT_CYCLES) {
            const uint32_t fillSec = static_cast<uint32_t>(420.0f + noise * 18.0f);
            const uint32_t deplSec = static_cast<uint32_t>(7200.0f + noise * 300.0f);
            simEngine.ingestCompletedSession(makeSimulatedSession(
                i + 1U, sensors::SensorType::FLOAT_SWITCH, fillSec, 0.0f, 0.0f, 0.0f, cfgRev,
                calRev));
            simEngine.ingestConsumptionObservation(
                makeSimulatedConsumption(sensors::SensorType::FLOAT_SWITCH, deplSec, 0.0f, 0.0f,
                                         0.0f, true),
                storage::DataQuality::SIMULATED, cfgRev, calRev);
            ++rep.sessionsGenerated;
            ++rep.observationsGenerated;
        } else if (scenario == PredictiveScenario::NORMAL_REED_CYCLES) {
            const uint32_t fillSec = static_cast<uint32_t>(600.0f + noise * 25.0f);
            simEngine.ingestCompletedSession(makeSimulatedSession(
                i + 1U, sensors::SensorType::RESISTIVE_REED, fillSec, 25.0f, 85.0f, 600.0f, cfgRev,
                calRev, true, true));
            simEngine.ingestConsumptionObservation(
                makeSimulatedConsumption(sensors::SensorType::RESISTIVE_REED, 3600UL, 85.0f, 75.0f,
                                         100.0f + noise * 8.0f),
                storage::DataQuality::SIMULATED, cfgRev, calRev);
            ++rep.sessionsGenerated;
            ++rep.observationsGenerated;
        } else if (scenario == PredictiveScenario::PUMP_DEGRADATION) {
            // Progressive fill-rate decline from 60 L/min down to ~35 L/min
            const float rateLpm    = fmaxf(32.0f, 60.0f - static_cast<float>(i) * 2.2f);
            const uint32_t fillSec = static_cast<uint32_t>((600.0f / rateLpm) * 60.0f);
            simEngine.ingestCompletedSession(makeSimulatedSession(
                i + 1U, sensors::SensorType::PRESSURE_HX710, fillSec, 30.0f, 90.0f, 600.0f, cfgRev,
                calRev));
            ++rep.sessionsGenerated;
        } else if (scenario == PredictiveScenario::OUTLIER_SESSIONS) {
            const bool isSpike     = (i == 6U);
            const uint32_t fillSec = isSpike ? 1600UL
                                             : static_cast<uint32_t>(600.0f + noise * 15.0f);
            simEngine.ingestCompletedSession(makeSimulatedSession(
                i + 1U, sensors::SensorType::PRESSURE_HX710, fillSec, 30.0f, 90.0f, 600.0f, cfgRev,
                calRev));
            ++rep.sessionsGenerated;
        } else if (scenario == PredictiveScenario::MODEL_DRIFT_SHIFT) {
            const float baseSec    = (i < 7U) ? 500.0f : 900.0f;
            const uint32_t fillSec = static_cast<uint32_t>(baseSec + noise * 12.0f);
            simEngine.ingestCompletedSession(makeSimulatedSession(
                i + 1U, sensors::SensorType::PRESSURE_HX710, fillSec, 30.0f, 90.0f, 600.0f, cfgRev,
                calRev));
            ++rep.sessionsGenerated;
        } else {
            // NORMAL_PRESSURE_CYCLES / VARIABLE_FILL_RATE / SIMULTANEOUS_FILL_AND_DRAW / PEAKS
            const float rateJitter = (scenario == PredictiveScenario::VARIABLE_FILL_RATE)
                                         ? (noise * 60.0f)
                                         : (noise * 18.0f);
            const uint32_t fillSec = static_cast<uint32_t>(600.0f + rateJitter);
            const float volL       = (scenario == PredictiveScenario::SIMULTANEOUS_FILL_AND_DRAW)
                                         ? 520.0f
                                         : 600.0f;
            simEngine.ingestCompletedSession(makeSimulatedSession(
                i + 1U, sensors::SensorType::PRESSURE_HX710, fillSec, 30.0f, 90.0f, volL, cfgRev,
                calRev));
            const float dropL = (scenario == PredictiveScenario::MORNING_EVENING_PEAKS && (i & 1U))
                                    ? 180.0f
                                    : (90.0f + noise * 10.0f);
            simEngine.ingestConsumptionObservation(
                makeSimulatedConsumption(sensors::SensorType::PRESSURE_HX710, 3600UL, 85.0f,
                                         85.0f - (dropL / 10.0f), dropL),
                storage::DataQuality::SIMULATED, cfgRev, calRev);
            ++rep.sessionsGenerated;
            ++rep.observationsGenerated;
        }
    }

    prediction::LiveControlObservation live{};
    live.activeSensorType       = (scenario == PredictiveScenario::NORMAL_FLOAT_CYCLES)
                                      ? sensors::SensorType::FLOAT_SWITCH
                                      : ((scenario == PredictiveScenario::NORMAL_REED_CYCLES)
                                             ? sensors::SensorType::RESISTIVE_REED
                                             : sensors::SensorType::PRESSURE_HX710);
    live.directMeasurementValid = true;
    live.isFloatOnly            = (scenario == PredictiveScenario::NORMAL_FLOAT_CYCLES);
    live.hasLevelPct            = !live.isFloatOnly;
    live.measuredLevelPct       = 60.0f;
    live.hasVolumeLiters        = !live.isFloatOnly;
    live.measuredVolumeLiters   = 600.0f;
    live.sensorUncertaintyPct   = 2.0f;
    live.floatCycleStartKnown   = true;
    simEngine.stepEvaluation(live, nullptr);

    const prediction::PredictionTelemetrySnapshot& t = simEngine.getTelemetry();
    rep.durationMaeSec              = t.errorSummary.durationMaeSec;
    rep.durationRmseSec             = t.errorSummary.durationRmseSec;
    rep.durationNormalizedMaePct    = t.errorSummary.durationNormalizedMaePct;
    rep.durationIntervalCoveragePct = t.errorSummary.durationIntervalCoveragePct;
    rep.learnedFillRateLpm          = t.netFillRateLpm;
    rep.learnedDepletionLph         = t.netDepletionLph;
    rep.anomalyFlagged              = (t.anomalies.increasingFillingDuration ||
                                       t.anomalies.decliningNetFillRate ||
                                       t.anomalies.modelDriftDetected);
    rep.modelReady                  = simEngine.isReady();
    return rep;
}

}  // namespace sim
}  // namespace tankview
