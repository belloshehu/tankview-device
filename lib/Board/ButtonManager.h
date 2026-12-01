#ifndef TANKVIEW_BUTTON_MANAGER_H
#define TANKVIEW_BUTTON_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#include "HalInterfaces.h"
#include "app_config.h"

namespace tankview {
namespace hal {

enum class ButtonId : uint8_t {
    SW1 = 0,
    SW2 = 1,
    CHORD_SW1_SW2 = 2
};

enum class ButtonEventType : uint8_t {
    NONE = 0,
    PRESS,
    RELEASE,
    SHORT_CLICK,
    LONG_PRESS,
    REPEAT,
    CHORD_PRESS
};

struct ButtonEvent {
    ButtonId        id;
    ButtonEventType type;
    TimeMs          timestampMs;
    TimeMs          durationMs;
};

struct ButtonConfig {
    PinNumber sw1Pin;
    PinNumber sw2Pin;
    bool      activeLow;
    TimeMs    debounceMs;
    TimeMs    longPressMs;
    TimeMs    repeatMs;
};

// Debounces SW1 (GPIO26) and SW2 (GPIO27) and produces structured ButtonEvents
// in a fixed-size ring buffer (zero dynamic allocation).
// Phase 2 policy: Do NOT bind permanent application functions here.
class ButtonManager {
public:
    ButtonManager(IGpio& gpio, const IClock& clock);

    HalStatus init(const ButtonConfig& config);
    void poll();

    bool hasEvents() const;
    size_t pendingCount() const;
    bool popEvent(ButtonEvent& outEvent);
    void clearEvents();

    bool isPressed(ButtonId id) const;
    bool isInitialized() const { return initialized_; }
    uint32_t getDroppedEventCount() const { return droppedEvents_; }

private:
    struct ButtonState {
        PinNumber pin;
        bool      rawPressed;
        bool      debouncedPressed;
        TimeMs    lastRawChangeMs;
        TimeMs    pressedAtMs;
        TimeMs    lastRepeatMs;
        bool      longPressFired;
        bool      chordConsumed;
    };

    void pollSingle(uint8_t index, TimeMs nowMs);
    void enqueueEvent(ButtonId id, ButtonEventType type, TimeMs timestampMs, TimeMs durationMs);
    bool readPinPressed(PinNumber pin) const;

    IGpio&        gpio_;
    const IClock& clock_;
    ButtonConfig  config_;
    ButtonState   buttons_[2];
    bool          chordActive_;
    bool          initialized_;

    ButtonEvent   queue_[app_config::BUTTON_EVENT_QUEUE_SIZE];
    size_t        queueHead_;
    size_t        queueTail_;
    size_t        queueCount_;
    uint32_t      droppedEvents_;
};

}  // namespace hal
}  // namespace tankview

#endif  // TANKVIEW_BUTTON_MANAGER_H
