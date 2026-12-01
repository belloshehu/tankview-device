#include "ButtonManager.h"

namespace tankview {
namespace hal {

ButtonManager::ButtonManager(IGpio& gpio, const IClock& clock)
    : gpio_(gpio),
      clock_(clock),
      config_{kPinUnassigned, kPinUnassigned, true,
              app_config::BUTTON_DEBOUNCE_MS,
              app_config::BUTTON_LONG_PRESS_MS,
              app_config::BUTTON_REPEAT_MS},
      chordActive_(false),
      initialized_(false),
      queueHead_(0U),
      queueTail_(0U),
      queueCount_(0U),
      droppedEvents_(0U) {
    for (uint8_t i = 0; i < 2; ++i) {
        buttons_[i] = {kPinUnassigned, false, false, 0U, 0U, 0U, false, false};
    }
}

HalStatus ButtonManager::init(const ButtonConfig& config) {
    config_ = config;
    if (config_.debounceMs == 0U) {
        config_.debounceMs = app_config::BUTTON_DEBOUNCE_MS;
    }
    if (config_.longPressMs == 0U) {
        config_.longPressMs = app_config::BUTTON_LONG_PRESS_MS;
    }
    if (config_.repeatMs == 0U) {
        config_.repeatMs = app_config::BUTTON_REPEAT_MS;
    }

    buttons_[0].pin = config_.sw1Pin;
    buttons_[1].pin = config_.sw2Pin;

    const PinMode mode =
        config_.activeLow ? PinMode::GPIO_INPUT_PULLUP : PinMode::GPIO_INPUT_FLOATING;
    const TimeMs nowMs = clock_.millis();

    for (uint8_t i = 0; i < 2; ++i) {
        if (buttons_[i].pin != kPinUnassigned) {
            const HalStatus st = gpio_.configure(buttons_[i].pin, mode);
            if (st != HalStatus::OK) {
                initialized_ = false;
                return st;
            }
            const bool pressed = readPinPressed(buttons_[i].pin);
            buttons_[i].rawPressed       = pressed;
            buttons_[i].debouncedPressed = pressed;
            buttons_[i].lastRawChangeMs  = nowMs;
            buttons_[i].pressedAtMs      = pressed ? nowMs : 0U;
            buttons_[i].lastRepeatMs     = nowMs;
            buttons_[i].longPressFired   = false;
            buttons_[i].chordConsumed    = false;
        }
    }

    chordActive_ = buttons_[0].debouncedPressed && buttons_[1].debouncedPressed;
    clearEvents();
    droppedEvents_ = 0U;
    initialized_   = true;
    return HalStatus::OK;
}

bool ButtonManager::readPinPressed(PinNumber pin) const {
    if (pin == kPinUnassigned) {
        return false;
    }
    const bool level = gpio_.read(pin);
    return config_.activeLow ? !level : level;
}

void ButtonManager::poll() {
    if (!initialized_) {
        return;
    }

    const TimeMs nowMs = clock_.millis();
    pollSingle(0U, nowMs);
    pollSingle(1U, nowMs);

    const bool bothPressed = buttons_[0].debouncedPressed && buttons_[1].debouncedPressed;
    if (bothPressed && !chordActive_) {
        chordActive_              = true;
        buttons_[0].chordConsumed = true;
        buttons_[1].chordConsumed = true;
        enqueueEvent(ButtonId::CHORD_SW1_SW2, ButtonEventType::CHORD_PRESS, nowMs, 0U);
    } else if (!bothPressed) {
        chordActive_ = false;
    }
}

void ButtonManager::pollSingle(uint8_t index, TimeMs nowMs) {
    ButtonState& btn = buttons_[index];
    if (btn.pin == kPinUnassigned) {
        return;
    }

    const ButtonId id = (index == 0U) ? ButtonId::SW1 : ButtonId::SW2;
    const bool sample = readPinPressed(btn.pin);

    if (sample != btn.rawPressed) {
        btn.rawPressed      = sample;
        btn.lastRawChangeMs = nowMs;
    }

    const TimeMs stableElapsed = nowMs - btn.lastRawChangeMs;
    if (stableElapsed >= config_.debounceMs && btn.debouncedPressed != btn.rawPressed) {
        btn.debouncedPressed = btn.rawPressed;
        if (btn.debouncedPressed) {
            btn.pressedAtMs    = nowMs;
            btn.lastRepeatMs   = nowMs;
            btn.longPressFired = false;
            btn.chordConsumed  = false;
            enqueueEvent(id, ButtonEventType::PRESS, nowMs, 0U);
        } else {
            const TimeMs heldMs = nowMs - btn.pressedAtMs;
            enqueueEvent(id, ButtonEventType::RELEASE, nowMs, heldMs);
            if (!btn.longPressFired && !btn.chordConsumed) {
                enqueueEvent(id, ButtonEventType::SHORT_CLICK, nowMs, heldMs);
            }
            btn.longPressFired = false;
            btn.chordConsumed  = false;
        }
    }

    if (btn.debouncedPressed && !btn.chordConsumed) {
        const TimeMs heldMs = nowMs - btn.pressedAtMs;
        if (!btn.longPressFired && heldMs >= config_.longPressMs) {
            btn.longPressFired = true;
            btn.lastRepeatMs   = nowMs;
            enqueueEvent(id, ButtonEventType::LONG_PRESS, nowMs, heldMs);
        } else if (btn.longPressFired && (nowMs - btn.lastRepeatMs) >= config_.repeatMs) {
            btn.lastRepeatMs = nowMs;
            enqueueEvent(id, ButtonEventType::REPEAT, nowMs, heldMs);
        }
    }
}

void ButtonManager::enqueueEvent(ButtonId id, ButtonEventType type,
                                 TimeMs timestampMs, TimeMs durationMs) {
    if (queueCount_ >= app_config::BUTTON_EVENT_QUEUE_SIZE) {
        // Drop oldest event to keep ring buffer strictly bounded and fresh.
        queueHead_ = (queueHead_ + 1U) % app_config::BUTTON_EVENT_QUEUE_SIZE;
        --queueCount_;
        ++droppedEvents_;
    }

    queue_[queueTail_] = {id, type, timestampMs, durationMs};
    queueTail_         = (queueTail_ + 1U) % app_config::BUTTON_EVENT_QUEUE_SIZE;
    ++queueCount_;
}

bool ButtonManager::hasEvents() const {
    return queueCount_ > 0U;
}

size_t ButtonManager::pendingCount() const {
    return queueCount_;
}

bool ButtonManager::popEvent(ButtonEvent& outEvent) {
    if (queueCount_ == 0U) {
        return false;
    }
    outEvent   = queue_[queueHead_];
    queueHead_ = (queueHead_ + 1U) % app_config::BUTTON_EVENT_QUEUE_SIZE;
    --queueCount_;
    return true;
}

void ButtonManager::clearEvents() {
    queueHead_  = 0U;
    queueTail_  = 0U;
    queueCount_ = 0U;
}

bool ButtonManager::isPressed(ButtonId id) const {
    if (id == ButtonId::SW1) {
        return buttons_[0].debouncedPressed;
    }
    if (id == ButtonId::SW2) {
        return buttons_[1].debouncedPressed;
    }
    return buttons_[0].debouncedPressed && buttons_[1].debouncedPressed;
}

}  // namespace hal
}  // namespace tankview
