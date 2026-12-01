#ifndef TANKVIEW_IDISPLAY_SCREEN_H
#define TANKVIEW_IDISPLAY_SCREEN_H

#include <stdint.h>

#include "ButtonManager.h"
#include "DisplayTypes.h"
#include "IGraphicalDisplay.h"

namespace tankview {
namespace display {

// Pluggable screen interface for DisplayManager.
// Prepared to host future application screens (Home, Pump Status, Sensor Diagnostics,
// Predictive Mode, Connectivity, Settings, Fault) without modifying DisplayManager.
class IDisplayScreen {
public:
    virtual ~IDisplayScreen() = default;

    virtual ScreenId getId() const = 0;
    virtual const char* getTitle() const = 0;

    virtual void onEnter() {}
    virtual void onExit() {}

    // Returns true if the screen needs to redraw at nowMs (state changed or animation frame due).
    virtual bool needsRedraw(hal::TimeMs nowMs) const = 0;

    // Render frame into display buffer (DisplayManager calls clear() and update()).
    virtual void render(IGraphicalDisplay& display, hal::TimeMs nowMs) = 0;

    // Consume structured button events without hardcoding permanent Phase 2 bindings.
    // Return a DisplayNavAction if the screen requests navigation, or NONE otherwise.
    virtual DisplayNavAction onButtonEvent(const hal::ButtonEvent& event) {
        (void)event;
        return DisplayNavAction::NONE;
    }
};

}  // namespace display
}  // namespace tankview

#endif  // TANKVIEW_IDISPLAY_SCREEN_H
