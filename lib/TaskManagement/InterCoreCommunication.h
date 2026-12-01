#ifndef TANKVIEW_INTER_CORE_COMMUNICATION_H
#define TANKVIEW_INTER_CORE_COMMUNICATION_H

#include <stddef.h>
#include <stdint.h>

#ifdef ARDUINO
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#endif

#include "HalTypes.h"
#include "HistoricalPayloads.h"
#include "PredictionEngine.h"
#include "PredictionRecommendation.h"
#include "PredictionTelemetry.h"
#include "PumpTelemetry.h"
#include "SafetyTelemetry.h"
#include "StorageTelemetry.h"
#include "TaskDiagnostics.h"
#include "WiFiTypes.h"
#include "app_config.h"

namespace tankview {
namespace tasks {

// Immutable versioned snapshot published by Core 1 ControlSafetyTask -> Core 0 consumers.
struct ControlStateSnapshot {
    uint32_t                            snapshotSequence;
    uint32_t                            configRevision;
    uint32_t                            calibrationRevision;
    hal::TimeMs                         timestampMs;
    prediction::LiveControlObservation  liveObs;
    pump::PumpTelemetrySnapshot         pumpTelemetry;
    safety::SafetyTelemetrySnapshot     safetyTelemetry;
};

enum class StorageWorkType : uint8_t {
    NONE = 0,
    WATER_LEVEL,
    FLOAT_TRANSITION,
    PUMP_SESSION,
    CONSUMPTION_OBS,
    MODEL_CHECKPOINT,
    RESET_LEARNED_MODELS
};

struct StorageWorkItem {
    StorageWorkType                         type;
    uint32_t                                configRevision;
    uint32_t                                calibrationRevision;
    bool                                    simulated;
    storage::DataQuality                    quality;
    storage::PersistedWaterLevelRecord      waterLevel;
    storage::PersistedFloatTransitionRecord floatTransition;
    storage::PersistedPumpSession           pumpSession;
    storage::PersistedConsumptionObservation consumptionObs;
};

enum class UiActionType : uint8_t {
    NONE = 0,
    RESET_LEARNED_MODELS,
    REQUEST_MODEL_CHECKPOINT,
    ACK_ALL_FAULTS
};

struct UiActionMessage {
    UiActionType type;
    uint32_t     configRevision;
    hal::TimeMs  createdAtMs;
};

// Thread-safe inter-core communication hub (Phase 7 Section 6).
// - Uses FreeRTOS queues & single-level copy-only mutexes on ESP32 (never bare volatile,
//   never nested mutexes).
// - Emergency shutdown on Core 1 NEVER acquires any lock or queue in this hub!
// - Explicitly tracks queue overflows and rejects stale/outdated-revision recommendations.
class InterCoreHub {
public:
    InterCoreHub();
    ~InterCoreHub();

    bool init(bool simulateInitFailure = false);
    bool isInitialized() const { return initialized_; }

    // Snapshot channels (bounded timeout on ESP32; Core 1 never blocks waiting for Core 0)
    bool publishControlSnapshot(const ControlStateSnapshot& snap);
    bool readControlSnapshot(ControlStateSnapshot& outSnap) const;

    bool publishPredictionTelemetry(const prediction::PredictionTelemetrySnapshot& snap);
    bool readPredictionTelemetry(prediction::PredictionTelemetrySnapshot& outSnap) const;

    bool publishStorageTelemetry(const storage::StorageTelemetrySnapshot& snap);
    bool readStorageTelemetry(storage::StorageTelemetrySnapshot& outSnap) const;

    bool publishNetworkTelemetry(const network::NetworkTelemetrySnapshot& snap);
    bool readNetworkTelemetry(network::NetworkTelemetrySnapshot& outSnap) const;

    // Bounded queues with explicit overflow handling
    bool enqueueStorageWork(const StorageWorkItem& item);
    bool dequeueStorageWork(StorageWorkItem& outItem);
    size_t getStorageQueueDepth() const;

    bool enqueueRecommendation(const prediction::PredictiveRecommendationRecord& rec);
    // Automatically rejects expired or outdated-configRevision recommendations!
    bool dequeueValidRecommendation(uint32_t activeConfigRevision, hal::TimeMs nowMs,
                                    prediction::PredictiveRecommendationRecord& outRec);
    size_t getRecommendationQueueDepth() const;

    bool enqueueUiAction(const UiActionMessage& msg);
    bool dequeueUiAction(UiActionMessage& outMsg);
    size_t getUiActionQueueDepth() const;

    bool enqueueNetworkCommand(const network::NetworkCommand& cmd);
    bool dequeueNetworkCommand(network::NetworkCommand& outCmd);
    size_t getNetworkCommandQueueDepth() const;

    bool enqueueNetworkEvent(const network::NetworkEvent& evt);
    bool dequeueNetworkEvent(network::NetworkEvent& outEvt);
    size_t getNetworkEventQueueDepth() const;

    // Lock contention & overflow counters for MulticoreDiagnostics
    uint32_t getStorageOverflows() const { return storageOverflows_; }
    uint32_t getRecommendationOverflows() const { return recOverflows_; }
    uint32_t getStaleRecommendationsRejected() const { return staleRecRejected_; }
    uint32_t getUiActionOverflows() const { return uiOverflows_; }
    uint32_t getNetworkCmdOverflows() const { return netCmdOverflows_; }
    uint32_t getNetworkEvtOverflows() const { return netEvtOverflows_; }
    uint32_t getLockTimeouts() const { return lockTimeouts_; }

    // Host test hook to simulate mutex contention without blocking emergency shutdown
    void setSimulatedLockContention(bool busy) { simulatedLockBusy_ = busy; }

private:
    bool initialized_;
    bool simulatedLockBusy_;

    ControlStateSnapshot                    controlSnap_;
    bool                                    hasControlSnap_;
    prediction::PredictionTelemetrySnapshot predSnap_;
    bool                                    hasPredSnap_;
    storage::StorageTelemetrySnapshot       storSnap_;
    bool                                    hasStorSnap_;
    network::NetworkTelemetrySnapshot       netSnap_;
    bool                                    hasNetSnap_;

    uint32_t storageOverflows_;
    uint32_t recOverflows_;
    uint32_t staleRecRejected_;
    uint32_t uiOverflows_;
    uint32_t netCmdOverflows_;
    uint32_t netEvtOverflows_;
    mutable uint32_t lockTimeouts_;

#ifdef ARDUINO
    SemaphoreHandle_t controlMtx_;
    SemaphoreHandle_t predMtx_;
    SemaphoreHandle_t storMtx_;
    SemaphoreHandle_t netMtx_;
    QueueHandle_t     storageQueue_;
    QueueHandle_t     recQueue_;
    QueueHandle_t     uiQueue_;
    QueueHandle_t     netCmdQueue_;
    QueueHandle_t     netEvtQueue_;
#else
    StorageWorkItem                            storageRing_[app_config::IPC_STORAGE_QUEUE_DEPTH];
    size_t                                     storageHead_;
    size_t                                     storageCount_;

    prediction::PredictiveRecommendationRecord recRing_[app_config::IPC_RECOMMENDATION_QUEUE_DEPTH];
    size_t                                     recHead_;
    size_t                                     recCount_;

    UiActionMessage                            uiRing_[app_config::IPC_UI_ACTION_QUEUE_DEPTH];
    size_t                                     uiHead_;
    size_t                                     uiCount_;

    network::NetworkCommand                    netCmdRing_[app_config::IPC_NET_CMD_QUEUE_DEPTH];
    size_t                                     netCmdHead_;
    size_t                                     netCmdCount_;

    network::NetworkEvent                      netEvtRing_[app_config::IPC_NET_EVT_QUEUE_DEPTH];
    size_t                                     netEvtHead_;
    size_t                                     netEvtCount_;
#endif
};

}  // namespace tasks
}  // namespace tankview

#endif  // TANKVIEW_INTER_CORE_COMMUNICATION_H
