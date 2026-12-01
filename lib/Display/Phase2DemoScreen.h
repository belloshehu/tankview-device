#ifndef TANKVIEW_PHASE2_DEMO_SCREEN_H
#define TANKVIEW_PHASE2_DEMO_SCREEN_H

#include <stdint.h>

#include "IDisplayScreen.h"
#include "app_config.h"

namespace tankview {
namespace display {

// Minimal Phase 2 hardware demonstration screen:
//  - TankView 2.0 branding
//  - Firmware version
//  - Display initialization status
//  - Graphical tank with illustrative simulated water level
//  - Explicit "SIMULATED" marker & "PUMP: OFF" safe state
// NEVER energizes the pump or represents simulated values as real sensor readings.
class Phase2DemoScreen : public IDisplayScreen {
public:
    explicit Phase2DemoScreen(uint8_t simulatedLevelPct = app_config::DEMO_SIMULATED_LEVEL_PCT,
                              bool animateWave = true);

    ScreenId getId() const override { return ScreenId::DEMO_PHASE2; }
    const char* getTitle() const override { return "Phase 2 Demo"; }

    void onEnter() override;
    bool needsRedraw(hal::TimeMs nowMs) const override;
    void render(IGraphicalDisplay& display, hal::TimeMs nowMs) override;
    DisplayNavAction onButtonEvent(const hal::ButtonEvent& event) override;

    void setSimulatedLevelPct(uint8_t pct);
    void setAnimateWave(bool animate);
    void setDisplayInitOk(bool initOk);

    uint8_t getSimulatedLevelPct() const { return simulatedLevelPct_; }
    uint32_t getButtonEventsSeen() const { return buttonEventsSeen_; }
    hal::ButtonEvent getLastButtonEvent() const { return lastButtonEvent_; }

private:
    uint8_t          simulatedLevelPct_;
    bool             animateWave_;
    bool             displayInitOk_;
    bool             dirty_;
    uint8_t          wavePhase_;
    hal::TimeMs      lastWaveStepMs_;
    uint32_t         buttonEventsSeen_;
    hal::ButtonEvent lastButtonEvent_;
};

}  // namespace display
}  // namespace tankview

#endif  // TANKVIEW_PHASE2_DEMO_SCREEN_H
