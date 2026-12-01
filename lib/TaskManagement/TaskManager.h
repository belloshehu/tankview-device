#ifndef TANKVIEW_TASK_MANAGER_H
#define TANKVIEW_TASK_MANAGER_H

#include <stdint.h>

#ifdef ARDUINO
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif

#include "HalInterfaces.h"
#include "InterCoreCommunication.h"
#include "TaskConfiguration.h"
#include "TaskDiagnostics.h"

namespace tankview {
namespace tasks {

using TaskStepFn = void (*)(void* userCtx);

struct TaskCallbacks {
    TaskStepFn controlSafetyStep;
    TaskStepFn predictionStep;
    TaskStepFn storageStep;
    TaskStepFn displayUiStep;
    void*      userCtx;
    TaskStepFn networkStep;
    TaskStepFn authWorkerStep;

    TaskCallbacks(TaskStepFn ctrl = nullptr, TaskStepFn pred = nullptr, TaskStepFn stor = nullptr,
                  TaskStepFn ui = nullptr, void* ctx = nullptr, TaskStepFn net = nullptr,
                  TaskStepFn authW = nullptr)
        : controlSafetyStep(ctrl),
          predictionStep(pred),
          storageStep(stor),
          displayUiStep(ui),
          userCtx(ctx),
          networkStep(net),
          authWorkerStep(authW) {}
};

// Manages the 4-task ESP32 Dual-Core FreeRTOS lifecycle (Core 1 ControlSafetyTask; Core 0
// PredictionTask, StorageTask, DisplayUiTask) with safe fallback on task creation failure
// and full deterministic host-native stepping support.
class TaskManager {
public:
    TaskManager(const hal::IClock& clock, InterCoreHub& hub);

    // Launches pinned FreeRTOS tasks on ESP32 (or initializes deterministic host scheduler).
    // Returns false and enables safe fallback mode if any task creation fails.
    bool startTasks(const TaskCallbacks& callbacks, bool simulateCreateFailure = false);

    // Explicit host-native / fallback execution hooks
    void runSingleStep(TaskId id);
    void notifyTask(TaskId id);
    void stopAll();

    bool isMulticoreActive() const { return multicoreActive_; }
    bool isFallbackMode() const { return fallbackMode_; }
    MulticoreDiagnosticsSnapshot getDiagnostics() const;
    TaskDiagnosticsTracker& getTracker() { return tracker_; }

private:
#ifdef ARDUINO
    struct TrampolineCtx {
        TaskManager* mgr;
        TaskId       id;
    };
    static void taskEntryTrampoline(void* arg);
    void runFreeRtosTaskLoop(TaskId id);
    TaskHandle_t  handles_[static_cast<uint8_t>(TaskId::COUNT)];
    TrampolineCtx trampolines_[static_cast<uint8_t>(TaskId::COUNT)];
#endif

    const hal::IClock&     clock_;
    InterCoreHub&          hub_;
    TaskCallbacks          callbacks_;
    TaskDiagnosticsTracker tracker_;
    bool                   multicoreActive_;
    bool                   fallbackMode_;
    bool                   stopRequested_;
    hal::TimeMs            lastStepMs_[static_cast<uint8_t>(TaskId::COUNT)];
};

}  // namespace tasks
}  // namespace tankview

#endif  // TANKVIEW_TASK_MANAGER_H
