#ifndef TANKVIEW_BLE_RESOURCE_POLICY_H
#define TANKVIEW_BLE_RESOURCE_POLICY_H

#include <stdint.h>

#include "ResourceManager.h"
#include "app_config.h"

namespace tankview {
namespace ble {

// Integrates BLE as an optional Core 0 communication service with ResourceManager (Section 38).
// - NEVER controls the pump relay or weakens SafetyManager interlocks.
// - Progressively throttles BLE telemetry, sheds historical transfers, rejects new connections,
//   and requests graceful BLE suspension under PRESSURE_CRITICAL.
class BleResourcePolicy {
public:
    explicit BleResourcePolicy(const resources::ResourceManager* resourceManager = nullptr);

    void attachResourceManager(const resources::ResourceManager* resourceManager) {
        resourceManager_ = resourceManager;
    }

    bool allowBleInit() const;
    bool allowAdvertising() const;
    bool allowNewConnection(uint8_t currentConnections) const;
    bool allowHistoryTransfer() const;
    bool allowDiagnosticsTelemetry() const;
    bool shouldSuspendBle() const;
    uint8_t getTelemetryIntervalMultiplier() const;
    resources::ResourcePressureState getCurrentPressure() const;

private:
    const resources::ResourceManager* resourceManager_;
};

}  // namespace ble
}  // namespace tankview

#endif  // TANKVIEW_BLE_RESOURCE_POLICY_H
