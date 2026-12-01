#ifndef TANKVIEW_STORAGE_MANAGER_H
#define TANKVIEW_STORAGE_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#include "CalibrationStore.h"
#include "DeviceConfigStore.h"
#include "HalInterfaces.h"
#include "HistoricalAggregator.h"
#include "HistoricalLogFile.h"
#include "HistoricalPayloads.h"
#include "HistoricalRecord.h"
#include "IFileSystem.h"
#include "IKeyValueStore.h"
#include "LearningDataRepository.h"
#include "OperationalStatistics.h"
#include "SafetyMetadataStore.h"
#include "StorageResult.h"
#include "StorageRetention.h"
#include "StorageTelemetry.h"
#include "TimeService.h"
#include "app_config.h"

namespace tankview {
namespace storage {

struct InterruptedSessionRecoveryReport {
    bool                 interruptedDetected;
    bool                 duplicateAvoided;
    uint32_t             recoveredSessionId;
    uint32_t             previousBootId;
    sensors::SensorType  primarySensor;
    StorageResult        persistStatus;
};

struct StorageInitReport {
    StorageResult                    kvStatus;
    StorageResult                    fsStatus;
    ConfigLoadReport                 configReport;
    bool                             safetyMetadataLoaded;
    bool                             safetyMetadataCorrupted;
    bool                             historicalCorruptionRepaired;
    InterruptedSessionRecoveryReport interruptedSession;
};

// Centralized Phase 6 StorageManager (hybrid NVS + LittleFS).
// Guarantees:
//   - NEVER auto-formats LittleFS on mount failure.
//   - NEVER performs filesystem writes in the immediate emergency shutdown path.
//   - Uses bounded RAM queues, batch flushing, segment rotation, and retention enforcement.
//   - Preserves unresolved critical safety lockouts across restarts and factory resets.
class StorageManager {
public:
    StorageManager(IKeyValueStore& kv, IFileSystem& fs, const hal::IClock& clock,
                   timesvc::TimeService& timeService);

    StorageInitReport init(const StorageRetentionPolicy& policy = StorageRetentionPolicy::createDefault());

    // Periodic non-blocking flush & counter checkpoint scheduler (call in normal control loop,
    // NEVER inside emergency shutdown path).
    void tick();
    StorageResult flushPendingWrites();

    // Configuration & Calibration APIs
    const DeviceConfigurationRecord& getDeviceConfig() const { return deviceConfig_; }
    StorageResult saveDeviceConfig(const DeviceConfigurationRecord& cfg);
    calibration::CalibrationStore& getCalibrationStore() { return calibrationStore_; }
    const calibration::CalibrationStore& getCalibrationStore() const { return calibrationStore_; }

    // Persistent Safety Metadata & Lockout APIs (survive restarts)
    const PersistentSafetyMetadata& getSafetyMetadata() const { return safetyMeta_; }
    StorageResult persistSafetyMetadata(const PersistentSafetyMetadata& meta);

    // Power-loss-aware Pumping Session Lifecycle (Section 11)
    // Failed required session marker write MUST prevent physical pump activation!
    StorageResult beginDurablePumpSession(const ActiveSessionMarker& marker);
    StorageResult finalizeDurablePumpSession(const PersistedPumpSession& session);

    // Non-blocking historical enqueue APIs (bounded RAM queue -> batched LittleFS flush)
    StorageResult enqueueWaterLevel(const PersistedWaterLevelRecord& rec, uint32_t configRevision,
                                    bool simulated = false);
    StorageResult enqueueFloatTransition(const PersistedFloatTransitionRecord& rec,
                                         uint32_t configRevision, uint32_t calRevision,
                                         bool simulated = false);
    StorageResult enqueueConsumptionObservation(const PersistedConsumptionObservation& rec,
                                                uint32_t configRevision, uint32_t calRevision,
                                                bool simulated = false);
    StorageResult enqueueFaultRecord(const PersistedFaultRecord& rec, uint32_t configRevision,
                                     bool simulated = false);

    // Water-level smart recording helper (periodic + significant change + event triggers)
    bool shouldRecordWaterLevel(float levelPct, bool levelValid, WaterLevelTrigger trigger,
                                hal::TimeMs nowMs) const;
    void markWaterLevelRecorded(float levelPct, bool levelValid, hal::TimeMs nowMs);

    // Selective & Full Reset operations (Phase 6 Section 27)
    // Full factory reset restores FLOAT_SWITCH default and NEVER clears active safety lockouts.
    StorageResult resetUserPreferences();
    StorageResult resetSensorConfiguration();
    StorageResult clearCalibrations(sensors::SensorType sensorType);
    StorageResult clearAllCalibrations();
    StorageResult clearHistoricalRecords();
    StorageResult resetOperationalStatistics();
    StorageResult fullFactoryReset(bool hasUnresolvedCriticalLockout);

    // Future offline-safe Cloud Synchronization checkpoint API (Phase 6 Section 28)
    uint32_t getCloudSyncCheckpoint() const { return cloudSyncCheckpointSeq_; }
    StorageResult advanceCloudSyncCheckpoint(uint32_t syncedSequence);

    // Read-only repositories, statistics, aggregation & telemetry
    stats::OperationalStatistics& getStatistics() { return stats_; }
    const stats::OperationalStatistics& getStatistics() const { return stats_; }
    const learning::LearningDataRepository& getLearningRepository() const { return learningRepo_; }
    const HistoricalLogFile& getSessionLog() const { return sessionsLog_; }
    const HistoricalLogFile& getWaterLevelLog() const { return levelsLog_; }
    const HistoricalLogFile& getFloatTransitionLog() const { return floatLog_; }
    const HistoricalLogFile& getConsumptionLog() const { return obsLog_; }
    const HistoricalLogFile& getFaultLog() const { return faultsLog_; }
    const HistoricalLogFile& getSafetyEventLog() const { return eventsLog_; }

    StorageResult computeAggregate(stats::AggregationWindowMode mode,
                                   stats::HistoricalAggregateSummary& outSummary,
                                   uint32_t targetBootId = 0U) const;

    StorageTelemetrySnapshot getTelemetrySnapshot() const;

private:
    struct PendingWriteItem {
        HistoricalRecordEnvelope envelope;
        uint8_t                  priority;  // 0 = critical/session/fault, 1 = standard
    };

    HistoricalRecordEnvelope buildEnvelope(HistoricalRecordType type, uint16_t schemaVer,
                                           uint32_t configRev, uint32_t calRev, DataQuality quality,
                                           bool syncEligible);
    StorageResult enqueueEnvelope(const HistoricalRecordEnvelope& env, uint8_t priority);
    StorageResult writeEnvelopeToLog(const HistoricalRecordEnvelope& env);
    void enforceRetentionIfNeeded();
    void loadCloudSyncCheckpoint();

    IKeyValueStore&                  kv_;
    IFileSystem&                     fs_;
    const hal::IClock&               clock_;
    timesvc::TimeService&            timeSvc_;
    StorageRetentionPolicy           retention_;

    DeviceConfigStore                configStore_;
    calibration::CalibrationStore    calibrationStore_;
    SafetyMetadataStore              safetyMetaStore_;
    stats::OperationalStatistics     stats_;

    HistoricalLogFile                sessionsLog_;
    HistoricalLogFile                levelsLog_;
    HistoricalLogFile                floatLog_;
    HistoricalLogFile                obsLog_;
    HistoricalLogFile                faultsLog_;
    HistoricalLogFile                eventsLog_;
    learning::LearningDataRepository learningRepo_;

    DeviceConfigurationRecord        deviceConfig_;
    PersistentSafetyMetadata         safetyMeta_;

    PendingWriteItem                 writeQueue_[app_config::STORAGE_WRITE_QUEUE_CAPACITY];
    size_t                           queueCount_;
    uint32_t                         nextRecordId_;
    uint32_t                         nextSequence_;
    uint32_t                         droppedNonCritical_;
    uint32_t                         retentionPruneCount_;
    uint32_t                         cloudSyncCheckpointSeq_;

    bool                             initialized_;
    bool                             kvReady_;
    bool                             fsMounted_;
    bool                             recoveryRequired_;
    bool                             corruptedRecordsRecovered_;
    StorageResult                    lastError_;
    hal::TimeMs                      lastFlushMs_;
    hal::TimeMs                      lastSuccessWriteMs_;
    uint32_t                         lastFlushDurationUs_;

    // Water-level smart throttle state
    bool                             hasLastLevelSample_;
    float                            lastRecordedLevelPct_;
    hal::TimeMs                      lastRecordedLevelMs_;
};

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_STORAGE_MANAGER_H
