#ifndef TANKVIEW_INDICATOR_CONTROLLER_H
#define TANKVIEW_INDICATOR_CONTROLLER_H

#include <stdint.h>

#include "HalInterfaces.h"
#include "app_config.h"
#include "board_config.h"

namespace tankview {
namespace hal {

// Priority-ordered LED and buzzer patterns (Phase 4 + Phase 5 Section 25).
enum class IndicatorPattern : uint8_t {
    NORMAL_OK = 0,
    PUMP_START_ACCEPTED,
    PUMP_STOPPED,
    SENSOR_CONFIG_CHANGED,
    START_REJECTED,
    COOLDOWN,
    WARNING,
    SENSOR_FAILURE,
    CRITICAL_FAULT,
    FAULT_LOCKOUT,
    FAULT_RECOVERED
};

struct IndicatorConfig {
    PinNumber redLedPin;
    PinNumber greenLedPin;
    PinNumber buzzerPin;
    bool      buzzerEnabled;

    static IndicatorConfig createDefault() {
        return {board_config::RED_LED_PIN, board_config::GREEN_LED_PIN,
                board_config::BUZZER_PIN, true};
    }
};

// Non-blocking status LED (Red=GPIO33, Green=GPIO32) and buzzer (GPIO13) controller.
// Supports priority arbitration and temporary audible alarm mute.
// Muting the buzzer NEVER clears faults or suppresses critical Red LED visual indications.
class IndicatorController {
public:
    IndicatorController(IGpio& gpio, const IClock& clock);

    HalStatus init(const IndicatorConfig& config = IndicatorConfig::createDefault());
    void setBasePattern(IndicatorPattern pattern);
    void triggerEventTone(IndicatorPattern eventPattern);

    // Temporarily mute audible buzzer without clearing any fault or suppressing visual LEDs.
    void muteAudibleAlarm(TimeMs durationMs);
    void clearAudibleMute();
    bool isAudibleMuted() const;
    void setBuzzerEnabled(bool enabled) { config_.buzzerEnabled = enabled; }
    bool isBuzzerEnabled() const { return config_.buzzerEnabled; }
    void setContinuousAlarmAllowed(bool allowed) { continuousAlarmAllowed_ = allowed; }
    void setAlarmBurstWindowMs(TimeMs burstMs) { alarmBurstWindowMs_ = burstMs; }

    static uint8_t patternPriority(IndicatorPattern pattern);

    void tick();

    IndicatorPattern getActivePattern() const { return basePattern_; }
    bool isRedLedOn() const { return redOn_; }
    bool isGreenLedOn() const { return greenOn_; }
    bool isBuzzerOn() const { return buzzerOn_; }
    bool isInitialized() const { return initialized_; }

private:
    void applyOutputs(bool red, bool green, bool buzzer);

    IGpio&           gpio_;
    const IClock&    clock_;
    IndicatorConfig  config_;
    bool             initialized_;
    IndicatorPattern basePattern_;
    TimeMs           patternEnteredMs_;
    IndicatorPattern eventPattern_;
    bool             eventActive_;
    TimeMs           eventStartMs_;
    bool             audibleMuted_;
    TimeMs           muteStartMs_;
    TimeMs           muteDurationMs_;
    bool             continuousAlarmAllowed_;
    TimeMs           alarmBurstWindowMs_;
    bool             redOn_;
    bool             greenOn_;
    bool             buzzerOn_;
};

}  // namespace hal
}  // namespace tankview

#endif  // TANKVIEW_INDICATOR_CONTROLLER_H
