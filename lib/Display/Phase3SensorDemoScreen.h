#ifndef TANKVIEW_PHASE3_SENSOR_DEMO_SCREEN_H
#define TANKVIEW_PHASE3_SENSOR_DEMO_SCREEN_H

#include <stdint.h>

#include "IDisplayScreen.h"
#include "SensorManager.h"

namespace tankview {
namespace display {

// Phase 3 ST7567 128x64 monochrome GLCD sensor monitoring demonstration screen.
// Displays:
//  - TankView 2.0 branding
//  - Active sensor type and health state
//  - Graphical tank + water-level % when valid continuous/discrete reading exists
//  - Threshold status (e.g. >=90% / <90%) for float-only configs without fabricating %
//  - Raw ADC / voltage / resistance + CAL REQUIRED warning when uncalibrated
//  - LEVEL UNKNOWN / active fault indication when unavailable
//  - Explicit MEAS vs. SIM source badge and PUMP: OFF safe indicator
// Does NOT permanently assign functions to SW1 or SW2.
class Phase3SensorDemoScreen : public IDisplayScreen {
public:
    explicit Phase3SensorDemoScreen(const sensors::SensorManager& sensorManager);

    ScreenId getId() const override { return ScreenId::SENSOR_DIAGNOSTICS; }
    const char* getTitle() const override { return "Sensors"; }

    void onEnter() override;
    bool needsRedraw(hal::TimeMs nowMs) const override;
    void render(IGraphicalDisplay& display, hal::TimeMs nowMs) override;
    DisplayNavAction onButtonEvent(const hal::ButtonEvent& event) override;

    uint32_t getButtonEventsSeen() const { return buttonEventsSeen_; }

private:
    static const char* shortSensorName(sensors::SensorType type);
    static const char* shortHealthName(sensors::SensorHealthState health);
    static const char* shortSourceBadge(sensors::MeasurementSource source);

    const sensors::SensorManager& sensorManager_;
    bool                          dirty_;
    uint8_t                       wavePhase_;
    hal::TimeMs                   lastRefreshMs_;
    uint32_t                      buttonEventsSeen_;
};

}  // namespace display
}  // namespace tankview

#endif  // TANKVIEW_PHASE3_SENSOR_DEMO_SCREEN_H
