#ifndef TANKVIEW_DISPLAY_MANAGER_H
#define TANKVIEW_DISPLAY_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#include "ButtonManager.h"
#include "DisplayTypes.h"
#include "HalInterfaces.h"
#include "HardwareCapabilityRegistry.h"
#include "IDisplayScreen.h"
#include "IGraphicalDisplay.h"
#include "app_config.h"

namespace tankview {
namespace display {

// Modular screen & refresh orchestrator for TankView 2.0's monochrome graphical LCD.
// Guarantees:
//  - Non-blocking operation (never stalls pump control tasks)
//  - Configurable refresh interval (provisional default <= 5 FPS / 200 ms)
//  - Dirty-aware skipping of unnecessary I2C transfers
//  - Graceful degradation & non-blocking periodic recovery when LCD is absent/faulted
//  - Zero dynamic allocation (fixed-size screen registry)
//  - Structured ButtonEvent ingestion without hardcoding Phase 2 button mappings
class DisplayManager {
public:
    DisplayManager(IGraphicalDisplay& display, const hal::IClock& clock,
                   hal::HardwareCapabilityRegistry* registry = nullptr);

    void setRefreshIntervalMs(hal::TimeMs intervalMs);
    hal::TimeMs getRefreshIntervalMs() const { return refreshIntervalMs_; }

    void setRecoveryIntervalMs(hal::TimeMs intervalMs);
    hal::TimeMs getRecoveryIntervalMs() const { return recoveryIntervalMs_; }

    bool registerScreen(IDisplayScreen* screen);
    bool setActiveScreen(ScreenId id);
    bool nextScreen();
    bool prevScreen();

    ScreenId getActiveScreenId() const;
    size_t getRegisteredScreenCount() const { return screenCount_; }

    void forceRefresh() { forceRefresh_ = true; }

    // Phase 18.1: Runtime display contrast & idle sleep timeout control (ST7567 contrast preserved)
    bool setContrast(uint8_t contrast);
    uint8_t getContrast() const { return contrast_; }
    void setSleepTimeoutSec(uint16_t timeoutSec);
    uint16_t getSleepTimeoutSec() const { return sleepTimeoutSec_; }
    void wakeDisplay();
    bool isSleeping() const { return display_.isSleeping(); }

    // Consume all pending structured events from ButtonManager (non-blocking).
    size_t processButtonEvents(hal::ButtonManager& buttonManager);
    DisplayNavAction handleButtonEvent(const hal::ButtonEvent& event);

    // Non-blocking periodic tick. Returns true if a frame was rendered & flushed to hardware.
    bool tick();

    bool isDisplayAvailable() const { return display_.isAvailable(); }
    const DisplayStats& getStats() const { return stats_; }

private:
    int findScreenIndex(ScreenId id) const;
    void applyNavAction(DisplayNavAction action);
    void syncRegistryStatus(bool available);

    IGraphicalDisplay&               display_;
    const hal::IClock&               clock_;
    hal::HardwareCapabilityRegistry* registry_;

    IDisplayScreen* screens_[app_config::DISPLAY_MAX_SCREENS];
    size_t          screenCount_;
    int             activeIndex_;

    hal::TimeMs     refreshIntervalMs_;
    hal::TimeMs     recoveryIntervalMs_;
    hal::TimeMs     lastRenderMs_;
    hal::TimeMs     lastRecoveryAttemptMs_;
    hal::TimeMs     lastActivityMs_;
    uint8_t         contrast_;
    uint16_t        sleepTimeoutSec_;
    bool            hasRenderedOnce_;
    bool            forceRefresh_;

    DisplayStats    stats_;
};

}  // namespace display
}  // namespace tankview

#endif  // TANKVIEW_DISPLAY_MANAGER_H
