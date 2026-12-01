#ifndef TANKVIEW_HARDWARE_INIT_MANAGER_H
#define TANKVIEW_HARDWARE_INIT_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#include "ButtonManager.h"
#include "HalInterfaces.h"
#include "HardwareCapabilityRegistry.h"

namespace tankview {
namespace hal {

struct HardwareInitDependencies {
    IRelay*               pumpRelay;
    II2cBus*              lcdI2cBus;
    ButtonManager*        buttonManager;
    IOptionalPeripheral*  display;
    IWatchdog*            watchdog;
};

struct HardwareInitReport {
    bool   pumpSafeOffVerified;
    bool   coreReady;
    bool   i2cReady;
    bool   buttonsReady;
    bool   displayReady;
    bool   watchdogReady;
    size_t criticalFailureCount;
    size_t optionalFailureCount;
};

// Deterministic hardware bring-up manager.
// Invariant: Pump relay is ALWAYS forced OFF before initializing any peripheral.
// Invariant: Optional peripheral failures (such as the Surenoo ST7567 LCD)
//            are recorded in the capability registry and NEVER block core operation.
class HardwareInitManager {
public:
    explicit HardwareInitManager(HardwareCapabilityRegistry& registry);

    HardwareInitReport initializeAll(const HardwareInitDependencies& deps);
    const HardwareInitReport& getLastReport() const { return lastReport_; }

private:
    HardwareCapabilityRegistry& registry_;
    HardwareInitReport          lastReport_;
};

}  // namespace hal
}  // namespace tankview

#endif  // TANKVIEW_HARDWARE_INIT_MANAGER_H
