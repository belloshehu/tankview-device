#include "feature_config.h"
#if ENABLE_DEV_SIMULATION

#include "Phase2DemoScreen.h"

#include <stdio.h>

#include "version.h"

namespace tankview {
namespace display {

Phase2DemoScreen::Phase2DemoScreen(uint8_t simulatedLevelPct, bool animateWave)
    : simulatedLevelPct_(simulatedLevelPct > 100U ? 100U : simulatedLevelPct),
      animateWave_(animateWave),
      displayInitOk_(true),
      dirty_(true),
      wavePhase_(0U),
      lastWaveStepMs_(0U),
      buttonEventsSeen_(0U),
      lastButtonEvent_{hal::ButtonId::SW1, hal::ButtonEventType::NONE, 0U, 0U} {}

void Phase2DemoScreen::onEnter() {
    dirty_ = true;
}

void Phase2DemoScreen::setSimulatedLevelPct(uint8_t pct) {
    const uint8_t clamped = (pct > 100U) ? 100U : pct;
    if (clamped != simulatedLevelPct_) {
        simulatedLevelPct_ = clamped;
        dirty_             = true;
    }
}

void Phase2DemoScreen::setAnimateWave(bool animate) {
    if (animate != animateWave_) {
        animateWave_ = animate;
        dirty_       = true;
    }
}

void Phase2DemoScreen::setDisplayInitOk(bool initOk) {
    if (initOk != displayInitOk_) {
        displayInitOk_ = initOk;
        dirty_         = true;
    }
}

bool Phase2DemoScreen::needsRedraw(hal::TimeMs nowMs) const {
    if (dirty_) {
        return true;
    }
    if (animateWave_ && (nowMs - lastWaveStepMs_) >= app_config::DEMO_WAVE_STEP_MS) {
        return true;
    }
    return false;
}

void Phase2DemoScreen::render(IGraphicalDisplay& display, hal::TimeMs nowMs) {
    if (animateWave_ && (nowMs - lastWaveStepMs_) >= app_config::DEMO_WAVE_STEP_MS) {
        wavePhase_      = static_cast<uint8_t>((wavePhase_ + 1U) & 0x07U);
        lastWaveStepMs_ = nowMs;
    }

    // Header: TankView 2.0 branding + divider
    display.setDrawColor(DisplayColor::ON);
    display.setFont(DisplayFont::MEDIUM);
    display.drawText(2, 9, FW_PRODUCT_NAME);
    display.setFont(DisplayFont::SMALL);
    display.drawText(92, 8, "ST7567");
    display.drawLine(0, 11, 127, 11);

    // Left panel: Graphical tank with illustrative simulated water level
    display.drawWaterLevelIndicator(4, 15, 38, 46, simulatedLevelPct_, true, wavePhase_);

    // Right panel: Version, init status, simulated level, and safe pump status
    char lineBuf[24];
    display.setFont(DisplayFont::SMALL);

    snprintf(lineBuf, sizeof(lineBuf), "FW: v%s", FW_VERSION_STRING);
    display.drawText(48, 21, lineBuf);

    display.drawText(48, 31, displayInitOk_ ? "LCD: INIT OK" : "LCD: DEGRADED");

    snprintf(lineBuf, sizeof(lineBuf), "LVL: %u%%", static_cast<unsigned>(simulatedLevelPct_));
    display.drawText(48, 42, lineBuf);

    // Explicit banner ensuring simulated value is never mistaken for a real sensor reading
    display.drawRect(47, 45, 79, 10, false);
    display.drawText(51, 53, "SIMULATED");

    // Explicit Phase 2 safety invariant indicator
    display.drawText(48, 63, "PUMP: OFF");

    dirty_ = false;
}

DisplayNavAction Phase2DemoScreen::onButtonEvent(const hal::ButtonEvent& event) {
    // Phase 2 policy: observe structured button events without binding permanent actions.
    lastButtonEvent_ = event;
    ++buttonEventsSeen_;
    return DisplayNavAction::NONE;
}

}  // namespace display
}  // namespace tankview

#endif  // ENABLE_DEV_SIMULATION
