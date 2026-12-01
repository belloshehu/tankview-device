#ifndef TANKVIEW_PREDICTIVE_MAINTENANCE_ENGINE_H
#define TANKVIEW_PREDICTIVE_MAINTENANCE_ENGINE_H

#include <stddef.h>
#include <stdint.h>

#include "DiagnosticBaseline.h"
#include "DiagnosticTypes.h"
#include "HalInterfaces.h"
#include "MaintenanceScheduler.h"
#include "app_config.h"

namespace tankview {
namespace resources {
class ResourceManager;
}
namespace storage {
class IKeyValueStore;
}
namespace maintenance {

struct MaintenanceEngineConfig {
    bool     enabled;
    float    fillDurationWarnPct;       // Default +28% above baseline
    float    fillRateWarnDropPct;       // Default -25% below baseline
    float    depletionWarnMultiplier;   // Default 2.2x typical depletion
    uint8_t  persistenceRequired;       // Default 2 consecutive abnormal observations
    uint8_t  maxStartsPerHourAdvisory;  // Default 6 starts/hour
    uint32_t shortCycleSecThreshold;    // Default 45 s

    static MaintenanceEngineConfig createDefault() {
        return {true, 28.0f, 25.0f, 2.2f, app_config::DIAG_PERSISTENCE_REQUIRED, 6U, 45UL};
    }
};

// Centralized Phase 16 Predictive Maintenance & Advanced Fault Diagnostics Engine.
// - Runs event-driven & incrementally inside existing Core 0 PredictionTask (ZERO new FreeRTOS tasks!).
// - Reuses Phase 7 PredictionEngine telemetry/residuals, StorageManager KV persistence, and ResourceManager.
// - NEVER directly controls the pump relay, clears SafetyManager lockouts, or auto-recalibrates sensors.
class PredictiveMaintenanceEngine {
public:
    explicit PredictiveMaintenanceEngine(
        const hal::IClock& clock, storage::IKeyValueStore* kvStore = nullptr,
        const resources::ResourceManager* resourceManager = nullptr,
        const IElectricalDiagnosticExtension* elecExt     = nullptr);

    void init(const MaintenanceEngineConfig& cfg = MaintenanceEngineConfig::createDefault());
    void setConfig(const MaintenanceEngineConfig& cfg);
    const MaintenanceEngineConfig& getConfig() const { return cfg_; }

    // Event-driven ingestion triggers (Section 44)
    void onPumpSessionCompleted(const PumpSessionFeatureInput& in);
    void onDepletionObserved(const DepletionFeatureInput& in);
    void onSensorObservation(const SensorDiagnosticInput& in);
    void onPredictionEvaluated(bool directGroundTruthValid, float predictedDurationSec,
                               float actualDurationSec, uint32_t modelRevision,
                               uint32_t uptimeSec);
    void onControllerHealthObserved(const ControllerReliabilityInput& in);
    void onConfigurationChanged(sensors::SensorType primary, sensors::SensorType secondary,
                                bool calibrated, uint32_t configRevision,
                                uint32_t calibrationRevision, bool pumpReplaced = false);

    // Periodic bounded evaluation (schedules, flash-wear batched checkpoints, pressure deferral)
    void tick(uint32_t totalRuntimeHours, uint32_t totalStartCount, bool wallClockSynced,
              uint64_t nowEpochSec, uint32_t activeModelRevision = 0UL);

    // Authorized operator/admin actions
    bool acknowledgeFinding(uint32_t findingId);  // NEVER clears active persistent abnormality!
    bool recordMaintenance(MaintenanceCategory category, uint32_t operatingHours,
                           uint32_t startCount, bool wallClockSynced, uint64_t epochSec,
                           uint32_t relatedFindingId, uint32_t configRevision,
                           const char* technicianId, const char* notes, uint32_t& outRecordId);

    // Read-only introspection for REST, WebSocket, BLE, GLCD & SabiDude
    DiagnosticCapabilityProfile getCapabilities() const;
    DiagnosticStatusSnapshot getStatusSnapshot() const;
    size_t getFindingCount() const;
    const DiagnosticFinding* getFindingAt(size_t idx) const;
    const DiagnosticFinding* findFindingById(uint32_t findingId) const;
    const MaintenanceScheduler& getScheduler() const { return scheduler_; }
    MaintenanceScheduler& getScheduler() { return scheduler_; }
    const OperatingBaselineManager& getBaselines() const { return baselines_; }

    // Transport-independent notification queue (Firebase/push ready, Section 52)
    bool popPendingNotification(DiagnosticNotificationEvent& outEvt);
    uint32_t getLastProcessDurationUs() const { return lastProcessDurationUs_; }

private:
    DiagnosticFinding* upsertFinding(DiagnosticCode code, DiagnosticSeverity sev,
                                     DiagnosticConfidence conf, float baselineVal,
                                     float currentVal, float devPct, uint32_t uptimeSec,
                                     uint16_t evidenceFlag, bool requestSafetyEval);
    void recordHealthyObservationForCode(DiagnosticCode code, uint32_t uptimeSec);
    void emitNotification(DiagnosticNotificationType type, DiagnosticSeverity sev,
                          DiagnosticCode code, uint32_t findingId, uint32_t uptimeSec);
    DiagnosticConfidence computeConfidence(BaselineReadinessState readiness, uint16_t hits,
                                           bool calibrated, uint16_t evidenceFlags) const;
    void refreshHealthSummary();

    const hal::IClock&                    clock_;
    storage::IKeyValueStore*              kvStore_;
    const resources::ResourceManager*     resourceManager_;
    const IElectricalDiagnosticExtension* elecExt_;

    MaintenanceEngineConfig  cfg_;
    OperatingBaselineManager baselines_;
    MaintenanceScheduler     scheduler_;

    DiagnosticFinding           findings_[app_config::DIAG_MAX_FINDINGS];
    uint32_t                    nextFindingId_;
    DiagnosticNotificationEvent notifications_[app_config::DIAG_MAX_NOTIFICATIONS];
    size_t                      notifHead_;
    size_t                      notifCount_;
    uint32_t                    nextNotifId_;
    uint32_t                    lastNotifMsByCode_[8];

    // Runtime state & compact counters
    sensors::SensorType primarySensor_;
    sensors::SensorType secondarySensor_;
    bool                primaryCalibrated_;
    bool                wallClockSynced_;
    uint32_t            activeConfigRev_;
    uint32_t            activeModelRev_;
    uint32_t            eligibleSessions_;
    uint32_t            excludedSessions_;
    uint32_t            lastPumpStartUptimeSec_;
    uint16_t            shortCycleStreak_;
    uint16_t            runtimeLimitStreak_;
    uint16_t            stuckObservationStreak_;
    uint16_t            disagreementStreak_;
    uint16_t            floatInstabilityStreak_;
    uint16_t            reedNoiseStreak_;
    uint16_t            pressureTimeoutStreak_;
    uint16_t            pressureDriftStreak_;
    uint16_t            startsInWindow_;
    uint32_t            startWindowOriginSec_;
    uint32_t            lastCheckpointMs_;
    bool                dirtyForCheckpoint_;
    bool                resourceDeferred_;
    uint32_t            lastProcessDurationUs_;
    DiagnosticStatusSnapshot cachedStatus_;
};

}  // namespace maintenance
}  // namespace tankview

#endif  // TANKVIEW_PREDICTIVE_MAINTENANCE_ENGINE_H
