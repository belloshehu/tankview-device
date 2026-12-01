#ifndef TANKVIEW_PUMP_FEEDBACK_INTERFACE_H
#define TANKVIEW_PUMP_FEEDBACK_INTERFACE_H

#include <stdint.h>

namespace tankview {
namespace diagnostics {

// Pump & relay physical feedback states (Phase 5 Section 16).
// Commanding a relay OFF does NOT prove that physical contacts have opened.
enum class PumpFeedbackState : uint8_t {
    NOT_AVAILABLE = 0,
    COMMANDED_OFF,
    COMMANDED_ON,
    VERIFIED_OFF,
    VERIFIED_ON,
    FEEDBACK_MISMATCH
};

inline const char* pumpFeedbackStateToStr(PumpFeedbackState s) {
    switch (s) {
        case PumpFeedbackState::NOT_AVAILABLE:
            return "N/A";
        case PumpFeedbackState::COMMANDED_OFF:
            return "CMD_OFF";
        case PumpFeedbackState::COMMANDED_ON:
            return "CMD_ON";
        case PumpFeedbackState::VERIFIED_OFF:
            return "VER_OFF";
        case PumpFeedbackState::VERIFIED_ON:
            return "VER_ON";
        case PumpFeedbackState::FEEDBACK_MISMATCH:
            return "MISMATCH";
        default:
            return "UNK";
    }
}

struct PumpHardwareFeedback {
    bool              contactorFeedbackAvailable;
    bool              electricalSensingAvailable;
    PumpFeedbackState state;

    // Only valid when contactorFeedbackAvailable == true
    bool              commandedOnButNotOperating;
    bool              commandedOffButStillOperating;
    bool              relayContactFailure;

    // Only valid when electricalSensingAvailable == true
    bool              electricalOverload;
    bool              electricalUnderload;
    bool              supplyVoltageAbnormal;

    bool              simulated;

    static PumpHardwareFeedback makeUnavailable(bool commandedOn) {
        PumpHardwareFeedback fb{};
        fb.contactorFeedbackAvailable = false;
        fb.electricalSensingAvailable = false;
        fb.state = commandedOn ? PumpFeedbackState::COMMANDED_ON : PumpFeedbackState::NOT_AVAILABLE;
        fb.simulated = false;
        return fb;
    }
};

// Future-ready abstraction for contactor auxiliary contacts and AC electrical sensing.
// Never assigns GPIO pins for unapproved peripherals or reports unverified faults as confirmed.
class IPumpFeedbackProvider {
public:
    virtual ~IPumpFeedbackProvider() = default;
    virtual PumpHardwareFeedback evaluate(bool commandedRelayOn) const = 0;
    virtual bool isContactorFeedbackAvailable() const = 0;
    virtual bool isElectricalSensingAvailable() const = 0;
};

// Production default for TankView V2 (CONTACTOR_FEEDBACK_PIN = PIN_UNASSIGNED, no AC monitor).
class UnavailablePumpFeedbackProvider : public IPumpFeedbackProvider {
public:
    PumpHardwareFeedback evaluate(bool commandedRelayOn) const override {
        return PumpHardwareFeedback::makeUnavailable(commandedRelayOn);
    }
    bool isContactorFeedbackAvailable() const override { return false; }
    bool isElectricalSensingAvailable() const override { return false; }
};

// Host/simulation provider for fault injection tests.
class MockPumpFeedbackProvider : public IPumpFeedbackProvider {
public:
    MockPumpFeedbackProvider()
        : contactorAvail_(false),
          electricalAvail_(false),
          actualRunning_(false),
          relayFailure_(false),
          overload_(false),
          underload_(false),
          voltageAbnormal_(false) {}

    PumpHardwareFeedback evaluate(bool commandedRelayOn) const override {
        PumpHardwareFeedback fb{};
        fb.contactorFeedbackAvailable = contactorAvail_;
        fb.electricalSensingAvailable = electricalAvail_;
        fb.simulated                  = true;

        if (!contactorAvail_) {
            fb.state = PumpFeedbackState::NOT_AVAILABLE;
        } else if (relayFailure_) {
            fb.state               = PumpFeedbackState::FEEDBACK_MISMATCH;
            fb.relayContactFailure = true;
            fb.commandedOnButNotOperating    = commandedRelayOn && !actualRunning_;
            fb.commandedOffButStillOperating = !commandedRelayOn && actualRunning_;
        } else if (commandedRelayOn && !actualRunning_) {
            fb.state                      = PumpFeedbackState::FEEDBACK_MISMATCH;
            fb.commandedOnButNotOperating = true;
        } else if (!commandedRelayOn && actualRunning_) {
            fb.state                         = PumpFeedbackState::FEEDBACK_MISMATCH;
            fb.commandedOffButStillOperating = true;
        } else {
            fb.state = actualRunning_ ? PumpFeedbackState::VERIFIED_ON
                                      : PumpFeedbackState::VERIFIED_OFF;
        }

        if (electricalAvail_) {
            fb.electricalOverload    = overload_;
            fb.electricalUnderload   = underload_;
            fb.supplyVoltageAbnormal = voltageAbnormal_;
        }
        return fb;
    }

    bool isContactorFeedbackAvailable() const override { return contactorAvail_; }
    bool isElectricalSensingAvailable() const override { return electricalAvail_; }

    void setContactorFeedbackAvailable(bool avail) { contactorAvail_ = avail; }
    void setElectricalSensingAvailable(bool avail) { electricalAvail_ = avail; }
    void setActualRunning(bool running) { actualRunning_ = running; }
    void setRelayContactFailure(bool failed) { relayFailure_ = failed; }
    void setElectricalFaults(bool overload, bool underload, bool voltageAbnorm) {
        overload_        = overload;
        underload_       = underload;
        voltageAbnormal_ = voltageAbnorm;
    }

private:
    bool contactorAvail_;
    bool electricalAvail_;
    bool actualRunning_;
    bool relayFailure_;
    bool overload_;
    bool underload_;
    bool voltageAbnormal_;
};

}  // namespace diagnostics
}  // namespace tankview

#endif  // TANKVIEW_PUMP_FEEDBACK_INTERFACE_H
