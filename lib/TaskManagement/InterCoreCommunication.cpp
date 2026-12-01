#include "InterCoreCommunication.h"

#include <string.h>

namespace tankview {
namespace tasks {

InterCoreHub::InterCoreHub()
    : initialized_(false),
      simulatedLockBusy_(false),
      controlSnap_{},
      hasControlSnap_(false),
      predSnap_{},
      hasPredSnap_(false),
      storSnap_{},
      hasStorSnap_(false),
      netSnap_{},
      hasNetSnap_(false),
      storageOverflows_(0U),
      recOverflows_(0U),
      staleRecRejected_(0U),
      uiOverflows_(0U),
      netCmdOverflows_(0U),
      netEvtOverflows_(0U),
      lockTimeouts_(0U)
#ifdef ARDUINO
      ,
      controlMtx_(nullptr),
      predMtx_(nullptr),
      storMtx_(nullptr),
      netMtx_(nullptr),
      storageQueue_(nullptr),
      recQueue_(nullptr),
      uiQueue_(nullptr),
      netCmdQueue_(nullptr),
      netEvtQueue_(nullptr)
#else
      ,
      storageHead_(0U),
      storageCount_(0U),
      recHead_(0U),
      recCount_(0U),
      uiHead_(0U),
      uiCount_(0U),
      netCmdHead_(0U),
      netCmdCount_(0U),
      netEvtHead_(0U),
      netEvtCount_(0U)
#endif
{
#ifndef ARDUINO
    memset(storageRing_, 0, sizeof(storageRing_));
    memset(recRing_, 0, sizeof(recRing_));
    memset(uiRing_, 0, sizeof(uiRing_));
    memset(netCmdRing_, 0, sizeof(netCmdRing_));
    memset(netEvtRing_, 0, sizeof(netEvtRing_));
#endif
}

InterCoreHub::~InterCoreHub() {
#ifdef ARDUINO
    if (controlMtx_ != nullptr) vSemaphoreDelete(controlMtx_);
    if (predMtx_ != nullptr) vSemaphoreDelete(predMtx_);
    if (storMtx_ != nullptr) vSemaphoreDelete(storMtx_);
    if (netMtx_ != nullptr) vSemaphoreDelete(netMtx_);
    if (storageQueue_ != nullptr) vQueueDelete(storageQueue_);
    if (recQueue_ != nullptr) vQueueDelete(recQueue_);
    if (uiQueue_ != nullptr) vQueueDelete(uiQueue_);
    if (netCmdQueue_ != nullptr) vQueueDelete(netCmdQueue_);
    if (netEvtQueue_ != nullptr) vQueueDelete(netEvtQueue_);
#endif
}

bool InterCoreHub::init(bool simulateInitFailure) {
    if (simulateInitFailure) {
        initialized_ = false;
        return false;
    }

#ifdef ARDUINO
    controlMtx_   = xSemaphoreCreateMutex();
    predMtx_      = xSemaphoreCreateMutex();
    storMtx_      = xSemaphoreCreateMutex();
    netMtx_       = xSemaphoreCreateMutex();
    storageQueue_ = xQueueCreate(app_config::IPC_STORAGE_QUEUE_DEPTH, sizeof(StorageWorkItem));
    recQueue_     = xQueueCreate(app_config::IPC_RECOMMENDATION_QUEUE_DEPTH,
                                 sizeof(prediction::PredictiveRecommendationRecord));
    uiQueue_      = xQueueCreate(app_config::IPC_UI_ACTION_QUEUE_DEPTH, sizeof(UiActionMessage));
    netCmdQueue_  = xQueueCreate(app_config::IPC_NET_CMD_QUEUE_DEPTH,
                                 sizeof(network::NetworkCommand));
    netEvtQueue_  = xQueueCreate(app_config::IPC_NET_EVT_QUEUE_DEPTH,
                                 sizeof(network::NetworkEvent));

    if (controlMtx_ == nullptr || predMtx_ == nullptr || storMtx_ == nullptr ||
        netMtx_ == nullptr || storageQueue_ == nullptr || recQueue_ == nullptr ||
        uiQueue_ == nullptr || netCmdQueue_ == nullptr || netEvtQueue_ == nullptr) {
        initialized_ = false;
        return false;
    }
#else
    storageHead_  = 0U;
    storageCount_ = 0U;
    recHead_      = 0U;
    recCount_     = 0U;
    uiHead_       = 0U;
    uiCount_      = 0U;
    netCmdHead_   = 0U;
    netCmdCount_  = 0U;
    netEvtHead_   = 0U;
    netEvtCount_  = 0U;
#endif

    storageOverflows_ = 0U;
    recOverflows_     = 0U;
    staleRecRejected_ = 0U;
    uiOverflows_      = 0U;
    netCmdOverflows_  = 0U;
    netEvtOverflows_  = 0U;
    lockTimeouts_     = 0U;
    initialized_      = true;
    return true;
}

bool InterCoreHub::publishControlSnapshot(const ControlStateSnapshot& snap) {
    if (!initialized_) {
        return false;
    }
    if (simulatedLockBusy_) {
        ++lockTimeouts_;
        return false;
    }
#ifdef ARDUINO
    // Core 1 NEVER blocks for long on snapshot publish (bounded 1 ms try-lock)
    if (xSemaphoreTake(controlMtx_, pdMS_TO_TICKS(1)) != pdTRUE) {
        ++lockTimeouts_;
        return false;
    }
    controlSnap_    = snap;
    hasControlSnap_ = true;
    xSemaphoreGive(controlMtx_);
    return true;
#else
    controlSnap_    = snap;
    hasControlSnap_ = true;
    return true;
#endif
}

bool InterCoreHub::readControlSnapshot(ControlStateSnapshot& outSnap) const {
    if (!initialized_ || !hasControlSnap_) {
        return false;
    }
    if (simulatedLockBusy_) {
        ++lockTimeouts_;
        return false;
    }
#ifdef ARDUINO
    if (xSemaphoreTake(controlMtx_, pdMS_TO_TICKS(5)) != pdTRUE) {
        ++lockTimeouts_;
        return false;
    }
    outSnap = controlSnap_;
    xSemaphoreGive(controlMtx_);
    return true;
#else
    outSnap = controlSnap_;
    return true;
#endif
}

bool InterCoreHub::publishPredictionTelemetry(const prediction::PredictionTelemetrySnapshot& snap) {
    if (!initialized_) {
        return false;
    }
    if (simulatedLockBusy_) {
        ++lockTimeouts_;
        return false;
    }
#ifdef ARDUINO
    if (xSemaphoreTake(predMtx_, pdMS_TO_TICKS(5)) != pdTRUE) {
        ++lockTimeouts_;
        return false;
    }
    predSnap_    = snap;
    hasPredSnap_ = true;
    xSemaphoreGive(predMtx_);
    return true;
#else
    predSnap_    = snap;
    hasPredSnap_ = true;
    return true;
#endif
}

bool InterCoreHub::readPredictionTelemetry(prediction::PredictionTelemetrySnapshot& outSnap) const {
    if (!initialized_ || !hasPredSnap_) {
        return false;
    }
    if (simulatedLockBusy_) {
        ++lockTimeouts_;
        return false;
    }
#ifdef ARDUINO
    if (xSemaphoreTake(predMtx_, pdMS_TO_TICKS(2)) != pdTRUE) {
        ++lockTimeouts_;
        return false;
    }
    outSnap = predSnap_;
    xSemaphoreGive(predMtx_);
    return true;
#else
    outSnap = predSnap_;
    return true;
#endif
}

bool InterCoreHub::publishStorageTelemetry(const storage::StorageTelemetrySnapshot& snap) {
    if (!initialized_) {
        return false;
    }
    if (simulatedLockBusy_) {
        ++lockTimeouts_;
        return false;
    }
#ifdef ARDUINO
    if (xSemaphoreTake(storMtx_, pdMS_TO_TICKS(5)) != pdTRUE) {
        ++lockTimeouts_;
        return false;
    }
    storSnap_    = snap;
    hasStorSnap_ = true;
    xSemaphoreGive(storMtx_);
    return true;
#else
    storSnap_    = snap;
    hasStorSnap_ = true;
    return true;
#endif
}

bool InterCoreHub::readStorageTelemetry(storage::StorageTelemetrySnapshot& outSnap) const {
    if (!initialized_ || !hasStorSnap_) {
        return false;
    }
    if (simulatedLockBusy_) {
        ++lockTimeouts_;
        return false;
    }
#ifdef ARDUINO
    if (xSemaphoreTake(storMtx_, pdMS_TO_TICKS(2)) != pdTRUE) {
        ++lockTimeouts_;
        return false;
    }
    outSnap = storSnap_;
    xSemaphoreGive(storMtx_);
    return true;
#else
    outSnap = storSnap_;
    return true;
#endif
}

bool InterCoreHub::enqueueStorageWork(const StorageWorkItem& item) {
    if (!initialized_) {
        return false;
    }
#ifdef ARDUINO
    // Strictly non-blocking send from Core 1!
    if (xQueueSend(storageQueue_, &item, 0) != pdTRUE) {
        ++storageOverflows_;
        return false;
    }
    return true;
#else
    if (storageCount_ >= app_config::IPC_STORAGE_QUEUE_DEPTH) {
        ++storageOverflows_;
        return false;
    }
    const size_t tail = (storageHead_ + storageCount_) % app_config::IPC_STORAGE_QUEUE_DEPTH;
    storageRing_[tail] = item;
    ++storageCount_;
    return true;
#endif
}

bool InterCoreHub::dequeueStorageWork(StorageWorkItem& outItem) {
    if (!initialized_) {
        return false;
    }
#ifdef ARDUINO
    return (xQueueReceive(storageQueue_, &outItem, 0) == pdTRUE);
#else
    if (storageCount_ == 0U) {
        return false;
    }
    outItem      = storageRing_[storageHead_];
    storageHead_ = (storageHead_ + 1U) % app_config::IPC_STORAGE_QUEUE_DEPTH;
    --storageCount_;
    return true;
#endif
}

size_t InterCoreHub::getStorageQueueDepth() const {
    if (!initialized_) {
        return 0U;
    }
#ifdef ARDUINO
    return static_cast<size_t>(uxQueueMessagesWaiting(storageQueue_));
#else
    return storageCount_;
#endif
}

bool InterCoreHub::enqueueRecommendation(const prediction::PredictiveRecommendationRecord& rec) {
    if (!initialized_) {
        return false;
    }
#ifdef ARDUINO
    if (xQueueSend(recQueue_, &rec, 0) != pdTRUE) {
        ++recOverflows_;
        return false;
    }
    return true;
#else
    if (recCount_ >= app_config::IPC_RECOMMENDATION_QUEUE_DEPTH) {
        ++recOverflows_;
        return false;
    }
    const size_t tail = (recHead_ + recCount_) % app_config::IPC_RECOMMENDATION_QUEUE_DEPTH;
    recRing_[tail]    = rec;
    ++recCount_;
    return true;
#endif
}

bool InterCoreHub::dequeueValidRecommendation(
    uint32_t activeConfigRevision, hal::TimeMs nowMs,
    prediction::PredictiveRecommendationRecord& outRec) {
    if (!initialized_) {
        return false;
    }
    while (true) {
        prediction::PredictiveRecommendationRecord candidate{};
#ifdef ARDUINO
        if (xQueueReceive(recQueue_, &candidate, 0) != pdTRUE) {
            return false;
        }
#else
        if (recCount_ == 0U) {
            return false;
        }
        candidate = recRing_[recHead_];
        recHead_  = (recHead_ + 1U) % app_config::IPC_RECOMMENDATION_QUEUE_DEPTH;
        --recCount_;
#endif
        const bool revMismatch = (activeConfigRevision != 0U && candidate.configRevision != 0U &&
                                  candidate.configRevision != activeConfigRevision);
        if (candidate.isExpired(nowMs) || revMismatch) {
            ++staleRecRejected_;
            continue;
        }
        outRec = candidate;
        return true;
    }
}

size_t InterCoreHub::getRecommendationQueueDepth() const {
    if (!initialized_) {
        return 0U;
    }
#ifdef ARDUINO
    return static_cast<size_t>(uxQueueMessagesWaiting(recQueue_));
#else
    return recCount_;
#endif
}

bool InterCoreHub::enqueueUiAction(const UiActionMessage& msg) {
    if (!initialized_) {
        return false;
    }
#ifdef ARDUINO
    if (xQueueSend(uiQueue_, &msg, 0) != pdTRUE) {
        ++uiOverflows_;
        return false;
    }
    return true;
#else
    if (uiCount_ >= app_config::IPC_UI_ACTION_QUEUE_DEPTH) {
        ++uiOverflows_;
        return false;
    }
    const size_t tail = (uiHead_ + uiCount_) % app_config::IPC_UI_ACTION_QUEUE_DEPTH;
    uiRing_[tail]     = msg;
    ++uiCount_;
    return true;
#endif
}

bool InterCoreHub::dequeueUiAction(UiActionMessage& outMsg) {
    if (!initialized_) {
        return false;
    }
#ifdef ARDUINO
    return (xQueueReceive(uiQueue_, &outMsg, 0) == pdTRUE);
#else
    if (uiCount_ == 0U) {
        return false;
    }
    outMsg  = uiRing_[uiHead_];
    uiHead_ = (uiHead_ + 1U) % app_config::IPC_UI_ACTION_QUEUE_DEPTH;
    --uiCount_;
    return true;
#endif
}

size_t InterCoreHub::getUiActionQueueDepth() const {
    if (!initialized_) {
        return 0U;
    }
#ifdef ARDUINO
    return static_cast<size_t>(uxQueueMessagesWaiting(uiQueue_));
#else
    return uiCount_;
#endif
}

bool InterCoreHub::publishNetworkTelemetry(const network::NetworkTelemetrySnapshot& snap) {
    if (!initialized_) {
        return false;
    }
    if (simulatedLockBusy_) {
        ++lockTimeouts_;
        return false;
    }
#ifdef ARDUINO
    if (xSemaphoreTake(netMtx_, pdMS_TO_TICKS(5)) != pdTRUE) {
        ++lockTimeouts_;
        return false;
    }
    netSnap_    = snap;
    hasNetSnap_ = true;
    xSemaphoreGive(netMtx_);
    return true;
#else
    netSnap_    = snap;
    hasNetSnap_ = true;
    return true;
#endif
}

bool InterCoreHub::readNetworkTelemetry(network::NetworkTelemetrySnapshot& outSnap) const {
    if (!initialized_ || !hasNetSnap_) {
        return false;
    }
    if (simulatedLockBusy_) {
        ++lockTimeouts_;
        return false;
    }
#ifdef ARDUINO
    if (xSemaphoreTake(netMtx_, pdMS_TO_TICKS(2)) != pdTRUE) {
        ++lockTimeouts_;
        return false;
    }
    outSnap = netSnap_;
    xSemaphoreGive(netMtx_);
    return true;
#else
    outSnap = netSnap_;
    return true;
#endif
}

bool InterCoreHub::enqueueNetworkCommand(const network::NetworkCommand& cmd) {
    if (!initialized_) {
        return false;
    }
#ifdef ARDUINO
    if (xQueueSend(netCmdQueue_, &cmd, 0) != pdTRUE) {
        ++netCmdOverflows_;
        return false;
    }
    return true;
#else
    if (netCmdCount_ >= app_config::IPC_NET_CMD_QUEUE_DEPTH) {
        ++netCmdOverflows_;
        return false;
    }
    const size_t tail  = (netCmdHead_ + netCmdCount_) % app_config::IPC_NET_CMD_QUEUE_DEPTH;
    netCmdRing_[tail]  = cmd;
    ++netCmdCount_;
    return true;
#endif
}

bool InterCoreHub::dequeueNetworkCommand(network::NetworkCommand& outCmd) {
    if (!initialized_) {
        return false;
    }
#ifdef ARDUINO
    return (xQueueReceive(netCmdQueue_, &outCmd, 0) == pdTRUE);
#else
    if (netCmdCount_ == 0U) {
        return false;
    }
    outCmd      = netCmdRing_[netCmdHead_];
    netCmdHead_ = (netCmdHead_ + 1U) % app_config::IPC_NET_CMD_QUEUE_DEPTH;
    --netCmdCount_;
    return true;
#endif
}

size_t InterCoreHub::getNetworkCommandQueueDepth() const {
    if (!initialized_) {
        return 0U;
    }
#ifdef ARDUINO
    return static_cast<size_t>(uxQueueMessagesWaiting(netCmdQueue_));
#else
    return netCmdCount_;
#endif
}

bool InterCoreHub::enqueueNetworkEvent(const network::NetworkEvent& evt) {
    if (!initialized_) {
        return false;
    }
#ifdef ARDUINO
    if (xQueueSend(netEvtQueue_, &evt, 0) != pdTRUE) {
        ++netEvtOverflows_;
        return false;
    }
    return true;
#else
    if (netEvtCount_ >= app_config::IPC_NET_EVT_QUEUE_DEPTH) {
        ++netEvtOverflows_;
        return false;
    }
    const size_t tail = (netEvtHead_ + netEvtCount_) % app_config::IPC_NET_EVT_QUEUE_DEPTH;
    netEvtRing_[tail] = evt;
    ++netEvtCount_;
    return true;
#endif
}

bool InterCoreHub::dequeueNetworkEvent(network::NetworkEvent& outEvt) {
    if (!initialized_) {
        return false;
    }
#ifdef ARDUINO
    return (xQueueReceive(netEvtQueue_, &outEvt, 0) == pdTRUE);
#else
    if (netEvtCount_ == 0U) {
        return false;
    }
    outEvt      = netEvtRing_[netEvtHead_];
    netEvtHead_ = (netEvtHead_ + 1U) % app_config::IPC_NET_EVT_QUEUE_DEPTH;
    --netEvtCount_;
    return true;
#endif
}

size_t InterCoreHub::getNetworkEventQueueDepth() const {
    if (!initialized_) {
        return 0U;
    }
#ifdef ARDUINO
    return static_cast<size_t>(uxQueueMessagesWaiting(netEvtQueue_));
#else
    return netEvtCount_;
#endif
}

}  // namespace tasks
}  // namespace tankview
