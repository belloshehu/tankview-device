#ifndef TANKVIEW_PREDICTION_ENGINE_H
#define TANKVIEW_PREDICTION_ENGINE_H

#include <stdint.h>

#include "ConsumptionModel.h"
#include "FillingDurationModel.h"
#include "FillingRateModel.h"
#include "FloatCycleModel.h"
#include "HalInterfaces.h"
#include "LearningDataRepository.h"
#include "LearningDataValidator.h"
#include "ModelPersistenceService.h"
#include "PredictionConfidence.h"
#include "PredictionEvaluator.h"
#include "PredictionRecommendation.h"
#include "PredictionTelemetry.h"
#include "PumpTelemetry.h"
#include "SafetyManager.h"
#include "TimeService.h"
#include "TimeToFullEstimator.h"
#include "TimeToRefillEstimator.h"
#include "WaterLevelEstimator.h"

namespace tankview {
namespace prediction {

struct PredictionEngineConfig {
    sensors::SensorType       primarySensor;
    sensors::FloatControlMode floatMode;
    bool                      hasFloatSpanVolume;
    float                     floatSpanLiters;
    bool                      tankGeometryValid;
    float                     tankCapacityLiters;
    bool                      calibrationValid;
    bool                      installationVerified;
    uint32_t                  configRevision;
    uint32_t                  calibrationRevision;
    float                     autoStartThresholdPct;
    float                     autoStopThresholdPct;
    uint32_t                  maxConfiguredRuntimeSec;
    uint16_t                  minValidSessions;
    bool                      allowSimulatedTraining;  // ALWAYS false in production!
    bool                      isSimulationInstance;    // ALWAYS false on physical hardware!

    static PredictionEngineConfig createProductionDefault() {
        PredictionEngineConfig c{};
        c.primarySensor          = sensors::SensorType::FLOAT_SWITCH;
        c.floatMode              = sensors::FloatControlMode::CABLE_HYSTERESIS;
        c.minValidSessions       = app_config::PRED_MIN_VALID_SESSIONS;
        c.autoStartThresholdPct  = 30.0f;
        c.autoStopThresholdPct   = 90.0f;
        c.maxConfiguredRuntimeSec = app_config::PUMP_DEFAULT_MAX_RUNTIME_SEC;
        c.allowSimulatedTraining = false;
        c.isSimulationInstance   = false;
        return c;
    }
};

struct LiveControlObservation {
    hal::TimeMs                 timestampMs;
    sensors::SensorType         activeSensorType;
    bool                        directMeasurementValid;
    bool                        secondaryMeasurementValid;
    bool                        isFloatOnly;
    bool                        hasLevelPct;
    float                       measuredLevelPct;
    bool                        hasVolumeLiters;
    float                       measuredVolumeLiters;
    float                       sensorUncertaintyPct;
    bool                        pumpCommandedOn;
    bool                        pumpVerifiedRunning;
    uint32_t                    currentPumpRunSec;
    bool                        highLevelSafetyActive;
    bool                        floatCycleStartKnown;
    bool                        floatSinceLastFillKnown;
    uint32_t                    elapsedSinceLastFillSec;
    bool                        unexpectedCondition;
    bool                        independentOverflowAvailable;
    bool                        dryRunProtectionAvailable;
};

// Centralized Phase 7 Predictive Intelligence Engine.
// - Completely decoupled from relay hardware (NEVER holds an IRelay or PumpController pointer).
// - Implements pump::IPredictionAdvisor strictly as an advisory source vetted by SafetyManager.
// - Executes incrementally in bounded compute steps suitable for Core 0 PredictionTask.
class PredictionEngine : public pump::IPredictionAdvisor {
public:
    PredictionEngine(const hal::IClock& clock, const timesvc::TimeService* timeService = nullptr,
                     const learning::LearningDataRepository* learningRepo = nullptr,
                     ModelPersistenceService* persistence = nullptr);

    void init(const PredictionEngineConfig& cfg);
    void reconfigure(const PredictionEngineConfig& cfg);

    // Boot-time recovery from dual-slot persistence; NEVER restores stale level as trusted current.
    ModelLoadReport loadPersistedModels();
    storage::StorageResult persistModelsIfDirty(bool force = false);
    storage::StorageResult resetLearnedModels(
        ModelInvalidationReason reason = ModelInvalidationReason::MANUAL_RESET);

    // Bounded incremental historical training (processes <= maxRecords per call, never full DB)
    size_t processHistoricalBatch(size_t maxRecords = app_config::PRED_PAGINATION_BATCH_SIZE);

    // Online incremental updates from newly completed observations (walk-forward evaluated first!)
    bool ingestCompletedSession(const storage::PersistedPumpSession& session);
    bool ingestFloatTransition(const storage::PersistedFloatTransitionRecord& ft,
                               storage::DataQuality quality, uint32_t configRev);
    bool ingestConsumptionObservation(const storage::PersistedConsumptionObservation& obs,
                                      storage::DataQuality quality, uint32_t configRev,
                                      uint32_t calRev);

    // Periodic evaluation step: updates water-level estimator, TTF, TTR, confidence, anomalies,
    // and generates a structured PredictiveRecommendation vetted by SafetyManager (if attached).
    void stepEvaluation(const LiveControlObservation& live,
                        const safety::SafetyManager* safetyManager = nullptr);

    // pump::IPredictionAdvisor contract (advisory only; production physical relay always blocked)
    bool isReady() const override;
    pump::PredictiveRecommendation evaluate() const override;

    // Read-only telemetry, recommendation & sub-model accessors
    const PredictionTelemetrySnapshot& getTelemetry() const { return telemetry_; }
    const PredictiveRecommendationRecord& getLatestRecommendation() const {
        return telemetry_.latestRecommendation;
    }
    const FillingDurationModel& getDurationModel() const { return durationModel_; }
    const FillingRateModel& getRateModel() const { return rateModel_; }
    const FloatCycleModel& getFloatCycleModel() const { return floatModel_; }
    const ConsumptionModel& getConsumptionModel() const { return consumptionModel_; }
    const WaterLevelEstimator& getWaterLevelEstimator() const { return levelEstimator_; }
    const PredictionEvaluator& getEvaluator() const { return evaluator_; }
    bool isDirty() const { return dirty_; }

private:
    ValidationContext buildValidationCtx() const;
    void extractWallClockHourDay(bool& outValid, uint8_t& outHour, bool& outWeekend) const;
    void updateTelemetryAndRecommendation(const LiveControlObservation& live,
                                          const safety::SafetyManager* safetyManager);
    ModelBundleState exportBundle() const;

    const hal::IClock&                      clock_;
    const timesvc::TimeService*             timeSvc_;
    const learning::LearningDataRepository* learningRepo_;
    ModelPersistenceService*                persistence_;

    PredictionEngineConfig                  cfg_;
    bool                                    initialized_;
    bool                                    dirty_;
    hal::TimeMs                             lastCheckpointMs_;
    size_t                                  sessionCursor_;
    size_t                                  obsCursor_;
    uint32_t                                nextRecommendationId_;

    FillingDurationModel                    durationModel_;
    FillingRateModel                        rateModel_;
    FloatCycleModel                         floatModel_;
    ConsumptionModel                        consumptionModel_;
    WaterLevelEstimator                     levelEstimator_;
    PredictionEvaluator                     evaluator_;

    PredictionTelemetrySnapshot             telemetry_;
    ModelBundleState                        bundleScratch_;
};

}  // namespace prediction
}  // namespace tankview

#endif  // TANKVIEW_PREDICTION_ENGINE_H
