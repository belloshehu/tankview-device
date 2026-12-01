#include "ApplicationCoordinator.h"

#include "feature_config.h"

namespace tankview {
namespace resources {

ApplicationCoordinator::ApplicationCoordinator(ResourceManager& resourceMgr)
    : resourceMgr_(resourceMgr),
      completedMask_(0U),
      readiness_(SystemReadinessState::BOOTING),
      activeProfile_(ENABLE_WEB_SERVER ? OperatingProfile::LOCAL_WEB
                                       : OperatingProfile::STANDALONE) {
    resourceMgr_.setActiveProfile(activeProfile_);
    resourceMgr_.setSystemReadiness(readiness_);
}

void ApplicationCoordinator::markStageCompleted(InitStage stage) {
    const uint8_t bit = static_cast<uint8_t>(stage);
    if (bit < 16U) {
        completedMask_ = static_cast<uint16_t>(completedMask_ | (1U << bit));
    }
    if (readiness_ == SystemReadinessState::BOOTING && bit >= 1U) {
        readiness_ = SystemReadinessState::INITIALIZING;
        resourceMgr_.setSystemReadiness(readiness_);
    }
}

bool ApplicationCoordinator::isStageCompleted(InitStage stage) const {
    const uint8_t bit = static_cast<uint8_t>(stage);
    if (bit >= 16U) {
        return false;
    }
    return (completedMask_ & (1U << bit)) != 0U;
}

bool ApplicationCoordinator::isCriticalBootReady() const {
    return isStageCompleted(InitStage::RELAY_SAFE_OFF) &&
           isStageCompleted(InitStage::SAFETY_AND_FAULT_MANAGER) &&
           isStageCompleted(InitStage::SENSOR_MANAGER) &&
           isStageCompleted(InitStage::PUMP_CONTROLLER);
}

SystemReadinessState ApplicationCoordinator::evaluateReadiness(const ReadinessInputs& in) {
    if (!in.initComplete) {
        readiness_ = isCriticalBootReady() ? SystemReadinessState::INITIALIZING
                                           : SystemReadinessState::BOOTING;
    } else if (in.criticalFailure) {
        readiness_ = SystemReadinessState::CRITICAL_FAILURE;
    } else if (in.safetyLockoutActive) {
        readiness_ = SystemReadinessState::RECOVERY_REQUIRED;
    } else if (in.configCorrupted) {
        readiness_ = SystemReadinessState::CONFIGURATION_REQUIRED;
    } else if (in.resourcePressure == ResourcePressureState::PRESSURE_CRITICAL) {
        readiness_ = SystemReadinessState::SAFE_MODE;
    } else if (in.calibrationRequired) {
        readiness_ = SystemReadinessState::CALIBRATION_REQUIRED;
    } else if (in.resourcePressure == ResourcePressureState::PRESSURE_HIGH ||
               in.resourcePressure == ResourcePressureState::PRESSURE_ELEVATED) {
        readiness_ = SystemReadinessState::RESOURCE_RESTRICTED;
    } else if (in.safetyDegraded || in.storageFaultActive) {
        readiness_ = SystemReadinessState::DEGRADED;
    } else {
        readiness_ = SystemReadinessState::OPERATIONAL;
    }
    resourceMgr_.setSystemReadiness(readiness_);
    return readiness_;
}

ProfileChangeResult ApplicationCoordinator::requestProfileChange(OperatingProfile target) {
    if (!isOperatingProfileSupported(target)) {
        return {false, activeProfile_, "PROFILE_UNAVAILABLE",
                "Requested operating profile requires unimplemented future services (Firebase/FULL coexistence)"};
    }
#if !ENABLE_WEB_SERVER
    if (target == OperatingProfile::LOCAL_WEB) {
        return {false, activeProfile_, "FEATURE_DISABLED",
                "LOCAL_WEB profile requires ENABLE_WEB_SERVER=1 compile-time flag"};
    }
#endif
#if !ENABLE_BLE
    if (target == OperatingProfile::MOBILE) {
        return {false, activeProfile_, "FEATURE_DISABLED",
                "MOBILE profile requires ENABLE_BLE=1 compile-time flag"};
    }
#endif
    activeProfile_ = target;
    resourceMgr_.setActiveProfile(activeProfile_);
    return {true, activeProfile_, nullptr, "Operating profile updated; pump remains unaffected"};
}

}  // namespace resources
}  // namespace tankview
