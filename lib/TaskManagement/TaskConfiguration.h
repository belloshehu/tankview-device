#ifndef TANKVIEW_TASK_CONFIGURATION_H
#define TANKVIEW_TASK_CONFIGURATION_H

#include <stdint.h>

#include "app_config.h"

namespace tankview {
namespace tasks {

enum class TaskId : uint8_t {
    CONTROL_SAFETY = 0,  // Core 1 — Deterministic sensors, safety, pump, buttons, indicators, TWDT
    PREDICTION,          // Core 0 — Incremental learning, estimation, evaluation
    STORAGE,             // Core 0 — Exclusive NVS & LittleFS datafs writer/reader
    DISPLAY_UI,          // Core 0 — 100 kHz I2C ST7567 GLCD & serial diagnostics
    NETWORK,             // Core 0 — Wi-Fi Manager, Provisioning, Captive Portal, mDNS, NTP, Web
    AUTH_WORKER,         // Core 0 — Bounded single-concurrency PBKDF2-HMAC-SHA256 worker (Prio 1)
    COUNT
};

struct TaskSpec {
    TaskId      id;
    const char* name;
    uint8_t     coreAffinity;    // 0 or 1 on ESP32 dual-core
    uint8_t     priority;        // Higher = more urgent; stays well below Wi-Fi(23)/Timer(22)
    uint32_t    stackBytes;
    uint32_t    periodMs;
    uint32_t    maxExecBudgetUs;
    bool        watchdogSubscribed;
};

inline const TaskSpec& getTaskSpec(TaskId id) {
    static const TaskSpec kSpecs[static_cast<uint8_t>(TaskId::COUNT)] = {
        {TaskId::CONTROL_SAFETY, "ControlSafety", 1U, app_config::TASK_CONTROL_PRIORITY,
         app_config::TASK_CONTROL_STACK_BYTES, app_config::TASK_CONTROL_PERIOD_MS,
         app_config::SYSTEM_LOOP_BUDGET_US, true},
        {TaskId::PREDICTION, "Prediction", 0U, app_config::TASK_PREDICTION_PRIORITY,
         app_config::TASK_PREDICTION_STACK_BYTES, app_config::TASK_PREDICTION_PERIOD_MS,
         250000UL, false},
        {TaskId::STORAGE, "Storage", 0U, app_config::TASK_STORAGE_PRIORITY,
         app_config::TASK_STORAGE_STACK_BYTES, app_config::TASK_STORAGE_PERIOD_MS,
         150000UL, false},
        {TaskId::DISPLAY_UI, "DisplayUI", 0U, app_config::TASK_DISPLAY_PRIORITY,
         app_config::TASK_DISPLAY_STACK_BYTES, app_config::TASK_DISPLAY_PERIOD_MS,
         180000UL, false},
        {TaskId::NETWORK, "Network", 0U, app_config::TASK_NETWORK_PRIORITY,
         app_config::TASK_NETWORK_STACK_BYTES, app_config::TASK_NETWORK_PERIOD_MS,
         150000UL, false},
        {TaskId::AUTH_WORKER, "AuthWorker", 0U, app_config::TASK_AUTH_WORKER_PRIORITY,
         app_config::TASK_AUTH_WORKER_STACK_BYTES, 200UL, 400000UL, false},
    };
    const uint8_t idx = static_cast<uint8_t>(id);
    return kSpecs[(idx < static_cast<uint8_t>(TaskId::COUNT)) ? idx : 0U];
}

}  // namespace tasks
}  // namespace tankview

#endif  // TANKVIEW_TASK_CONFIGURATION_H
