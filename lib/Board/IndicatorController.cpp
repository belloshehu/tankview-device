#include "IndicatorController.h"

namespace tankview {
namespace hal {

IndicatorController::IndicatorController(IGpio& gpio, const IClock& clock)
    : gpio_(gpio),
      clock_(clock),
      config_(IndicatorConfig::createDefault()),
      initialized_(false),
      basePattern_(IndicatorPattern::NORMAL_OK),
      patternEnteredMs_(0U),
      eventPattern_(IndicatorPattern::NORMAL_OK),
      eventActive_(false),
      eventStartMs_(0U),
      audibleMuted_(false),
      muteStartMs_(0U),
      muteDurationMs_(0U),
      continuousAlarmAllowed_(true),
      alarmBurstWindowMs_(app_config::BUZZER_ALARM_BURST_SEC * 1000UL),
      redOn_(false),
      greenOn_(false),
      buzzerOn_(false) {}

HalStatus IndicatorController::init(const IndicatorConfig& config) {
    config_ = config;
    if (config_.redLedPin != kPinUnassigned) {
        const HalStatus st = gpio_.configure(config_.redLedPin, PinMode::GPIO_OUTPUT);
        if (st != HalStatus::OK) {
            return st;
        }
    }
    if (config_.greenLedPin != kPinUnassigned) {
        const HalStatus st = gpio_.configure(config_.greenLedPin, PinMode::GPIO_OUTPUT);
        if (st != HalStatus::OK) {
            return st;
        }
    }
    if (config_.buzzerPin != kPinUnassigned) {
        const HalStatus st = gpio_.configure(config_.buzzerPin, PinMode::GPIO_OUTPUT);
        if (st != HalStatus::OK) {
            return st;
        }
    }
    initialized_ = true;
    applyOutputs(false, false, false);
    return HalStatus::OK;
}

uint8_t IndicatorController::patternPriority(IndicatorPattern pattern) {
    switch (pattern) {
        case IndicatorPattern::FAULT_LOCKOUT:
            return 6U;
        case IndicatorPattern::CRITICAL_FAULT:
            return 5U;
        case IndicatorPattern::SENSOR_FAILURE:
            return 4U;
        case IndicatorPattern::WARNING:
            return 3U;
        case IndicatorPattern::PUMP_START_ACCEPTED:
            return 2U;
        case IndicatorPattern::COOLDOWN:
            return 1U;
        default:
            return 0U;
    }
}

void IndicatorController::setBasePattern(IndicatorPattern pattern) {
    if (pattern != basePattern_) {
        patternEnteredMs_ = clock_.millis();
        // If transitioning into a brand-new critical/lockout state from a lower severity,
        // automatically unmute so the operator hears the new critical fault alarm.
        if (patternPriority(pattern) >= 5U && patternPriority(basePattern_) < 5U) {
            audibleMuted_ = false;
        }
        basePattern_ = pattern;
    }
}

void IndicatorController::triggerEventTone(IndicatorPattern eventPattern) {
    eventPattern_ = eventPattern;
    eventActive_  = true;
    eventStartMs_ = clock_.millis();
}

void IndicatorController::muteAudibleAlarm(TimeMs durationMs) {
    audibleMuted_   = true;
    muteStartMs_    = clock_.millis();
    muteDurationMs_ = durationMs;
}

void IndicatorController::clearAudibleMute() {
    audibleMuted_ = false;
}

bool IndicatorController::isAudibleMuted() const {
    if (!audibleMuted_) {
        return false;
    }
    if (muteDurationMs_ == 0U) {
        return true;
    }
    return (clock_.millis() - muteStartMs_) < muteDurationMs_;
}

void IndicatorController::applyOutputs(bool red, bool green, bool buzzer) {
    const bool muted = isAudibleMuted();
    if (audibleMuted_ && !muted) {
        audibleMuted_ = false;
    }

    redOn_    = red;
    greenOn_  = green;
    buzzerOn_ = config_.buzzerEnabled && !muted && buzzer;

    if (!initialized_) {
        return;
    }
    if (config_.redLedPin != kPinUnassigned) {
        gpio_.write(config_.redLedPin, redOn_);
    }
    if (config_.greenLedPin != kPinUnassigned) {
        gpio_.write(config_.greenLedPin, greenOn_);
    }
    if (config_.buzzerPin != kPinUnassigned) {
        gpio_.write(config_.buzzerPin, buzzerOn_);
    }
}

void IndicatorController::tick() {
    if (!initialized_) {
        return;
    }
    const TimeMs nowMs = clock_.millis();
    bool red           = false;
    bool green         = false;
    bool buzzer        = false;

    // Phase 5 Section 25 provisional priority-based LED & buzzer patterns:
    //  - NORMAL_OK            : Green steady
    //  - PUMP_START_ACCEPTED  : Green blinking (250 ms)
    //  - COOLDOWN             : Green slow blink (1000 ms)
    //  - WARNING / SENSOR_FAIL: Red slow blinking (750 ms) + intermittent buzzer chirp (100 ms / 4 s)
    //  - CRITICAL_FAULT       : Red fast blinking (200 ms) + repeating double-chirp pattern
    //  - FAULT_LOCKOUT        : Red steady + repeating critical buzzer chirp (until muted)
    // Bounded audible burst window: sound alert chirps on new fault onset for alarmBurstWindowMs_
    // (15 s default), then auto-silence buzzer while keeping Red LED & safety lockouts active.
    // During uncommissioned bench/initial setup (!continuousAlarmAllowed_), suppress repeating
    // alarm chirps while preserving Red LED visual indications and fail-safe pump lockout.
    const bool alarmBurstActive =
        continuousAlarmAllowed_ &&
        (alarmBurstWindowMs_ == 0U || (nowMs - patternEnteredMs_) < alarmBurstWindowMs_);

    switch (basePattern_) {
        case IndicatorPattern::NORMAL_OK:
            green = true;
            break;
        case IndicatorPattern::PUMP_START_ACCEPTED:
            green = ((nowMs / 250U) % 2U) == 0U;
            break;
        case IndicatorPattern::COOLDOWN:
            green = ((nowMs / 1000U) % 2U) == 0U;
            break;
        case IndicatorPattern::WARNING:
        case IndicatorPattern::SENSOR_FAILURE:
            red    = ((nowMs / 750U) % 2U) == 0U;
            buzzer = alarmBurstActive && ((nowMs % 4000U) < 100U);
            break;
        case IndicatorPattern::CRITICAL_FAULT: {
            red = ((nowMs / 200U) % 2U) == 0U;
            const TimeMs phase = nowMs % 1500U;
            buzzer = alarmBurstActive && ((phase < 120U) || (phase >= 240U && phase < 360U));
            break;
        }
        case IndicatorPattern::FAULT_LOCKOUT: {
            red = true;  // Red steady while locked out (never hidden by mute!)
            const TimeMs phase = nowMs % 2000U;
            buzzer = alarmBurstActive && ((phase < 150U) || (phase >= 300U && phase < 450U));
            break;
        }
        case IndicatorPattern::PUMP_STOPPED:
        case IndicatorPattern::SENSOR_CONFIG_CHANGED:
        case IndicatorPattern::START_REJECTED:
        case IndicatorPattern::FAULT_RECOVERED:
        default:
            green = true;
            break;
    }

    // Transient non-blocking event tone overlay
    if (eventActive_) {
        const TimeMs elapsed = nowMs - eventStartMs_;
        switch (eventPattern_) {
            case IndicatorPattern::PUMP_START_ACCEPTED:
            case IndicatorPattern::SENSOR_CONFIG_CHANGED:
            case IndicatorPattern::FAULT_RECOVERED:
                if (elapsed < 120U) {
                    buzzer = true;
                } else {
                    eventActive_ = false;
                }
                break;
            case IndicatorPattern::PUMP_STOPPED:
                if (elapsed < 80U) {
                    buzzer = true;
                } else {
                    eventActive_ = false;
                }
                break;
            case IndicatorPattern::START_REJECTED:
                if (elapsed < 80U || (elapsed >= 160U && elapsed < 240U)) {
                    buzzer = true;
                    red    = true;
                } else if (elapsed >= 240U) {
                    eventActive_ = false;
                }
                break;
            case IndicatorPattern::CRITICAL_FAULT:
            case IndicatorPattern::FAULT_LOCKOUT:
            case IndicatorPattern::SENSOR_FAILURE:
            case IndicatorPattern::WARNING:
                if (elapsed < 300U) {
                    buzzer = true;
                    red    = true;
                } else {
                    eventActive_ = false;
                }
                break;
            default:
                eventActive_ = false;
                break;
        }
    }

    applyOutputs(red, green, buzzer);
}

}  // namespace hal
}  // namespace tankview
