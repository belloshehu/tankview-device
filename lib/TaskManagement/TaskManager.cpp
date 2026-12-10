#include "TaskManager.h"

#include <string.h>

#ifdef ARDUINO
#include <Arduino.h>
#include <esp_task_wdt.h>
#endif

namespace tankview {
namespace tasks {

TaskManager::TaskManager(const hal::IClock& clock, InterCoreHub& hub)
    : clock_(clock),
      hub_(hub),
      callbacks_{},
      tracker_(),
      multicoreActive_(false),
      fallbackMode_(false),
      stopRequested_(false) {
    memset(lastStepMs_, 0, sizeof(lastStepMs_));
#ifdef ARDUINO
    memset(handles_, 0, sizeof(handles_));
    memset(trampolines_, 0, sizeof(trampolines_));
#endif
}

bool TaskManager::startTasks(const TaskCallbacks& callbacks, bool simulateCreateFailure) {
    callbacks_     = callbacks;
    stopRequested_ = false;
    tracker_.reset();

    if (simulateCreateFailure || !hub_.isInitialized() || callbacks_.controlSafetyStep == nullptr) {
        multicoreActive_ = false;
        fallbackMode_    = true;
        tracker_.setMulticoreStatus(false, true);
        return false;
    }

#ifdef ARDUINO
    for (uint8_t i = 0U; i < static_cast<uint8_t>(TaskId::COUNT); ++i) {
        const TaskId id = static_cast<TaskId>(i);
        // Phase 18 Task Consolidation: skip spawning optional Core 0 tasks when their
        // callback is consolidated (nullptr) into another Core 0 task (e.g., Prediction -> Storage).
        TaskStepFn stepFn = nullptr;
        switch (id) {
            case TaskId::CONTROL_SAFETY: stepFn = callbacks_.controlSafetyStep; break;
            case TaskId::PREDICTION:     stepFn = callbacks_.predictionStep; break;
            case TaskId::STORAGE:        stepFn = callbacks_.storageStep; break;
            case TaskId::DISPLAY_UI:     stepFn = callbacks_.displayUiStep; break;
            case TaskId::NETWORK:        stepFn = callbacks_.networkStep; break;
            case TaskId::AUTH_WORKER:    stepFn = callbacks_.authWorkerStep; break;
            default: break;
        }
        if (stepFn == nullptr) {
            handles_[i] = nullptr;
            tracker_.markTaskRunning(id, false);
            continue;
        }
        const TaskSpec& sp    = getTaskSpec(id);
        trampolines_[i].mgr   = this;
        trampolines_[i].id    = id;

        const BaseType_t rc = xTaskCreatePinnedToCore(
            TaskManager::taskEntryTrampoline, sp.name, sp.stackBytes, &trampolines_[i],
            sp.priority, &handles_[i], static_cast<BaseType_t>(sp.coreAffinity));
        if (rc != pdPASS || handles_[i] == nullptr) {
            stopAll();
            multicoreActive_ = false;
            fallbackMode_    = true;
            tracker_.setMulticoreStatus(false, true);
            return false;
        }
        tracker_.markTaskRunning(id, true);
    }
    multicoreActive_ = true;
    fallbackMode_    = false;
    tracker_.setMulticoreStatus(true, false);
    return true;
#else
    for (uint8_t i = 0U; i < static_cast<uint8_t>(TaskId::COUNT); ++i) {
        tracker_.markTaskRunning(static_cast<TaskId>(i), true);
    }
    multicoreActive_ = true;
    fallbackMode_    = false;
    tracker_.setMulticoreStatus(true, false);
    return true;
#endif
}

void TaskManager::runSingleStep(TaskId id) {
    const uint8_t idx = static_cast<uint8_t>(id);
    if (idx >= static_cast<uint8_t>(TaskId::COUNT)) {
        return;
    }
    const TaskSpec& sp       = getTaskSpec(id);
    const hal::TimeMs nowMs  = clock_.millis();
    uint32_t jitterUs        = 0UL;
    if (lastStepMs_[idx] != 0UL) {
        const uint32_t actualPeriodMs = static_cast<uint32_t>(nowMs - lastStepMs_[idx]);
        if (actualPeriodMs > sp.periodMs) {
            jitterUs = (actualPeriodMs - sp.periodMs) * 1000UL;
        }
    }
    lastStepMs_[idx] = nowMs;

    const hal::TimeUs startUs = clock_.micros();
    TaskStepFn fn             = nullptr;
    switch (id) {
        case TaskId::CONTROL_SAFETY:
            fn = callbacks_.controlSafetyStep;
            break;
        case TaskId::PREDICTION:
            fn = callbacks_.predictionStep;
            break;
        case TaskId::STORAGE:
            fn = callbacks_.storageStep;
            break;
        case TaskId::DISPLAY_UI:
            fn = callbacks_.displayUiStep;
            break;
        case TaskId::NETWORK:
            fn = callbacks_.networkStep;
            break;
        case TaskId::AUTH_WORKER:
            fn = callbacks_.authWorkerStep;
            break;
        default:
            break;
    }
    if (fn != nullptr) {
        fn(callbacks_.userCtx);
    }
    const uint32_t execUs = static_cast<uint32_t>(clock_.micros() - startUs);

    uint32_t stackFreeBytes = sp.stackBytes;
#ifdef ARDUINO
    if (handles_[idx] != nullptr) {
        stackFreeBytes = static_cast<uint32_t>(uxTaskGetStackHighWaterMark(handles_[idx])) *
                         sizeof(StackType_t);
    }
    tracker_.setMinFreeHeap(ESP.getMinFreeHeap());
#endif

    tracker_.recordIteration(id, execUs, jitterUs, stackFreeBytes, sp.watchdogSubscribed);
    tracker_.setQueueStats(hub_.getStorageQueueDepth(), hub_.getStorageOverflows(),
                           hub_.getRecommendationQueueDepth(), hub_.getRecommendationOverflows(),
                           hub_.getStaleRecommendationsRejected(), hub_.getUiActionQueueDepth(),
                           hub_.getUiActionOverflows(), hub_.getLockTimeouts());
}

void TaskManager::notifyTask(TaskId id) {
#ifdef ARDUINO
    const uint8_t idx = static_cast<uint8_t>(id);
    if (idx < static_cast<uint8_t>(TaskId::COUNT) && handles_[idx] != nullptr) {
        xTaskNotifyGive(handles_[idx]);
    }
#else
    (void)id;
#endif
}

void TaskManager::stopAll() {
    stopRequested_ = true;
#ifdef ARDUINO
    for (uint8_t i = 0U; i < static_cast<uint8_t>(TaskId::COUNT); ++i) {
        if (handles_[i] != nullptr) {
            vTaskDelete(handles_[i]);
            handles_[i] = nullptr;
        }
        tracker_.markTaskRunning(static_cast<TaskId>(i), false);
    }
#else
    for (uint8_t i = 0U; i < static_cast<uint8_t>(TaskId::COUNT); ++i) {
        tracker_.markTaskRunning(static_cast<TaskId>(i), false);
    }
#endif
    multicoreActive_ = false;
}

MulticoreDiagnosticsSnapshot TaskManager::getDiagnostics() const {
    return tracker_.getSnapshot();
}

#ifdef ARDUINO
void TaskManager::taskEntryTrampoline(void* arg) {
    if (arg != nullptr) {
        TrampolineCtx* ctx = static_cast<TrampolineCtx*>(arg);
        ctx->mgr->runFreeRtosTaskLoop(ctx->id);
    }
    vTaskDelete(nullptr);
}

void TaskManager::runFreeRtosTaskLoop(TaskId id) {
    const TaskSpec& sp = getTaskSpec(id);
    if (sp.watchdogSubscribed) {
        esp_task_wdt_add(nullptr);
    }

    TickType_t lastWake       = xTaskGetTickCount();
    const TickType_t periodTk = pdMS_TO_TICKS(sp.periodMs > 0U ? sp.periodMs : 10U);

    while (!stopRequested_) {
        runSingleStep(id);

        if (id == TaskId::CONTROL_SAFETY || id == TaskId::DISPLAY_UI) {
            vTaskDelayUntil(&lastWake, periodTk);
        } else {
            // Event-driven wakeup OR periodic timeout (never starves IDLE0)
            ulTaskNotifyTake(pdTRUE, periodTk);
        }
    }
}
#endif

}  // namespace tasks
}  // namespace tankview
