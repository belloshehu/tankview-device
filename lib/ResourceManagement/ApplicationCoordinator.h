#ifndef TANKVIEW_APPLICATION_COORDINATOR_H
#define TANKVIEW_APPLICATION_COORDINATOR_H

#include <stdint.h>

#include "ResourceManager.h"
#include "ResourceTypes.h"

namespace tankview {
namespace resources {

enum class InitStage : uint8_t {
    RELAY_SAFE_OFF = 0,
    HARDWARE_HAL,
    STORAGE_AND_SAFETY_META,
    SAFETY_AND_FAULT_MANAGER,
    SENSOR_MANAGER,
    PUMP_CONTROLLER,
    CRITICAL_CONTROL_READY,
    HISTORICAL_RECOVERY,
    PREDICTION_ENGINE,
    GLCD_AND_BUTTONS,
    RESOURCE_MONITORING,
    OPTIONAL_COMMUNICATION,
    READINESS_EVALUATED,
    COUNT
};

struct ReadinessInputs {
    bool                 initComplete;
    bool                 configCorrupted;
    bool                 calibrationRequired;
    bool                 safetyLockoutActive;
    bool                 safetyDegraded;
    bool                 storageFaultActive;
    bool                 criticalFailure;
    ResourcePressureState resourcePressure;
};

struct ProfileChangeResult {
    bool             accepted;
    OperatingProfile activeProfile;
    const char*      errorCode;
    const char*      message;
};

// Lightweight lifecycle, readiness & operating-profile coordinator (Phase 14 Sec 6-8, 14).
// Preserves single responsibility of existing domain managers (NOT a monolithic god class).
class ApplicationCoordinator {
public:
    explicit ApplicationCoordinator(ResourceManager& resourceMgr);

    void markStageCompleted(InitStage stage);
    bool isStageCompleted(InitStage stage) const;
    uint16_t getCompletedStageMask() const { return completedMask_; }
    bool isCriticalBootReady() const;

    // Evaluates authoritative unified SystemReadinessState (shared across GLCD, Serial, REST, WS)
    SystemReadinessState evaluateReadiness(const ReadinessInputs& in);
    SystemReadinessState getReadiness() const { return readiness_; }

    // Authorized runtime OperatingProfile control (never bypasses safety or auto-restarts pump)
    ProfileChangeResult requestProfileChange(OperatingProfile target);
    OperatingProfile getActiveProfile() const { return activeProfile_; }

private:
    ResourceManager&     resourceMgr_;
    uint16_t             completedMask_;
    SystemReadinessState readiness_;
    OperatingProfile     activeProfile_;
};

}  // namespace resources
}  // namespace tankview

#endif  // TANKVIEW_APPLICATION_COORDINATOR_H
