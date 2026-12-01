#include "BleResourcePolicy.h"

namespace tankview {
namespace ble {

BleResourcePolicy::BleResourcePolicy(const resources::ResourceManager* resourceManager)
    : resourceManager_(resourceManager) {}

resources::ResourcePressureState BleResourcePolicy::getCurrentPressure() const {
    if (!resourceManager_) {
        return resources::ResourcePressureState::PRESSURE_NORMAL;
    }
    return resourceManager_->getPressureState();
}

bool BleResourcePolicy::allowBleInit() const {
    const auto p = getCurrentPressure();
    return p != resources::ResourcePressureState::PRESSURE_CRITICAL;
}

bool BleResourcePolicy::allowAdvertising() const {
    const auto p = getCurrentPressure();
    return p == resources::ResourcePressureState::PRESSURE_NORMAL ||
           p == resources::ResourcePressureState::PRESSURE_ELEVATED;
}

bool BleResourcePolicy::allowNewConnection(uint8_t currentConnections) const {
    if (currentConnections >= app_config::BLE_MAX_CONNECTIONS) {
        return false;
    }
    const auto p = getCurrentPressure();
    return p == resources::ResourcePressureState::PRESSURE_NORMAL ||
           p == resources::ResourcePressureState::PRESSURE_ELEVATED;
}

bool BleResourcePolicy::allowHistoryTransfer() const {
    return getCurrentPressure() == resources::ResourcePressureState::PRESSURE_NORMAL;
}

bool BleResourcePolicy::allowDiagnosticsTelemetry() const {
    const auto p = getCurrentPressure();
    return p == resources::ResourcePressureState::PRESSURE_NORMAL ||
           p == resources::ResourcePressureState::PRESSURE_ELEVATED;
}

bool BleResourcePolicy::shouldSuspendBle() const {
    return getCurrentPressure() == resources::ResourcePressureState::PRESSURE_CRITICAL;
}

uint8_t BleResourcePolicy::getTelemetryIntervalMultiplier() const {
    switch (getCurrentPressure()) {
        case resources::ResourcePressureState::PRESSURE_NORMAL:
            return 1U;
        case resources::ResourcePressureState::PRESSURE_ELEVATED:
            return 2U;
        case resources::ResourcePressureState::PRESSURE_HIGH:
        case resources::ResourcePressureState::PRESSURE_CRITICAL:
        default:
            return 4U;
    }
}

}  // namespace ble
}  // namespace tankview
