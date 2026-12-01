#ifndef TANKVIEW_MOCK_BOARD_HAL_H
#define TANKVIEW_MOCK_BOARD_HAL_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "HalInterfaces.h"

namespace tankview {
namespace hal {

class MockClock : public IClock {
public:
    MockClock() : nowMs_(0U) {}

    TimeMs millis() const override { return nowMs_; }
    TimeUs micros() const override { return nowMs_ * 1000UL; }

    void setMillis(TimeMs ms) { nowMs_ = ms; }
    void advanceMs(TimeMs deltaMs) { nowMs_ += deltaMs; }

private:
    TimeMs nowMs_;
};

class MockGpio : public IGpio {
public:
    static constexpr size_t kMaxPins = 64U;

    MockGpio() {
        memset(modes_, 0, sizeof(modes_));
        memset(levels_, 0, sizeof(levels_));
        memset(configured_, 0, sizeof(configured_));
    }

    HalStatus configure(PinNumber pin, PinMode mode) override {
        if (pin < 0 || static_cast<size_t>(pin) >= kMaxPins) {
            return HalStatus::INVALID_ARG;
        }
        modes_[pin]      = mode;
        configured_[pin] = true;
        if (mode == PinMode::GPIO_INPUT_PULLUP) {
            levels_[pin] = true;
        }
        return HalStatus::OK;
    }

    bool read(PinNumber pin) const override {
        if (pin < 0 || static_cast<size_t>(pin) >= kMaxPins) {
            return false;
        }
        return levels_[pin];
    }

    HalStatus write(PinNumber pin, bool level) override {
        if (pin < 0 || static_cast<size_t>(pin) >= kMaxPins) {
            return HalStatus::INVALID_ARG;
        }
        levels_[pin] = level;
        return HalStatus::OK;
    }

    void setInputLevel(PinNumber pin, bool level) {
        if (pin >= 0 && static_cast<size_t>(pin) < kMaxPins) {
            levels_[pin] = level;
        }
    }

    bool isConfigured(PinNumber pin) const {
        if (pin < 0 || static_cast<size_t>(pin) >= kMaxPins) {
            return false;
        }
        return configured_[pin];
    }

    PinMode getMode(PinNumber pin) const {
        if (pin < 0 || static_cast<size_t>(pin) >= kMaxPins) {
            return PinMode::GPIO_INPUT_FLOATING;
        }
        return modes_[pin];
    }

private:
    PinMode modes_[kMaxPins];
    bool    levels_[kMaxPins];
    bool    configured_[kMaxPins];
};

class MockRelay : public IRelay {
public:
    explicit MockRelay(bool configured = true, bool safetyLockedOff = true)
        : configured_(configured),
          safetyLockedOff_(safetyLockedOff),
          initialized_(false),
          energized_(false),
          initCalls_(0U),
          forceOffCalls_(0U) {}

    HalStatus initSafeOff() override {
        ++initCalls_;
        energized_   = false;
        initialized_ = true;
        return configured_ ? HalStatus::OK : HalStatus::NOT_CONFIGURED;
    }

    HalStatus setEnergized(bool energized) override {
        if (!energized) {
            forceOff();
            return HalStatus::OK;
        }
        if (safetyLockedOff_) {
            forceOff();
            return HalStatus::SAFETY_LOCKED;
        }
        if (!configured_) {
            forceOff();
            return HalStatus::NOT_CONFIGURED;
        }
        if (!initialized_) {
            forceOff();
            return HalStatus::NOT_INITIALIZED;
        }
        energized_ = true;
        return HalStatus::OK;
    }

    void forceOff() override {
        ++forceOffCalls_;
        energized_ = false;
    }

    bool isEnergized() const override { return energized_; }
    bool isConfigured() const override { return configured_; }
    bool isSafetyLockedOff() const override { return safetyLockedOff_; }

    void setSafetyLockedOff(bool locked) {
        safetyLockedOff_ = locked;
        if (locked) {
            energized_ = false;
        }
    }

    uint32_t getInitCalls() const { return initCalls_; }
    uint32_t getForceOffCalls() const { return forceOffCalls_; }

private:
    bool     configured_;
    bool     safetyLockedOff_;
    bool     initialized_;
    bool     energized_;
    uint32_t initCalls_;
    uint32_t forceOffCalls_;
};

class MockAdc : public IAdc {
public:
    static constexpr size_t kMaxChannels = 64U;

    MockAdc()
        : available_(false),
          failInit_(false),
          nextError_(HalStatus::OK),
          readCount_(0U) {
        memset(rawValues_, 0, sizeof(rawValues_));
        memset(millivolts_, 0, sizeof(millivolts_));
    }

    HalStatus init() override {
        if (failInit_) {
            available_ = false;
            return HalStatus::BUS_ERROR;
        }
        available_ = true;
        return HalStatus::OK;
    }

    bool isAvailable() const override { return available_; }

    HalStatus readRaw(uint8_t channelOrPin, int32_t& outRaw) override {
        ++readCount_;
        if (!available_) {
            return HalStatus::NOT_INITIALIZED;
        }
        if (nextError_ != HalStatus::OK) {
            return nextError_;
        }
        if (channelOrPin >= kMaxChannels) {
            return HalStatus::INVALID_ARG;
        }
        outRaw = rawValues_[channelOrPin];
        return HalStatus::OK;
    }

    HalStatus readMillivolts(uint8_t channelOrPin, float& outMv) override {
        ++readCount_;
        if (!available_) {
            return HalStatus::NOT_INITIALIZED;
        }
        if (nextError_ != HalStatus::OK) {
            return nextError_;
        }
        if (channelOrPin >= kMaxChannels) {
            return HalStatus::INVALID_ARG;
        }
        outMv = millivolts_[channelOrPin];
        return HalStatus::OK;
    }

    void setChannel(uint8_t channelOrPin, int32_t raw, float mv) {
        if (channelOrPin < kMaxChannels) {
            rawValues_[channelOrPin]  = raw;
            millivolts_[channelOrPin] = mv;
        }
    }

    void setChannelVoltageMv(uint8_t channelOrPin, float mv) {
        int32_t raw = static_cast<int32_t>((mv / 3300.0f) * 4095.0f + 0.5f);
        if (raw < 0) {
            raw = 0;
        }
        if (raw > 4095) {
            raw = 4095;
        }
        setChannel(channelOrPin, raw, mv);
    }

    void setFailInit(bool fail) { failInit_ = fail; }
    void setError(HalStatus err) { nextError_ = err; }
    uint32_t getReadCount() const { return readCount_; }

private:
    bool      available_;
    bool      failInit_;
    HalStatus nextError_;
    uint32_t  readCount_;
    int32_t   rawValues_[kMaxChannels];
    float     millivolts_[kMaxChannels];
};

class MockHx710Bus : public IHx710Bus {
public:
    MockHx710Bus()
        : doutPin_(kPinUnassigned),
          sckPin_(kPinUnassigned),
          initialized_(false),
          failInit_(false),
          dataReady_(true),
          poweredDown_(false),
          injectedError_(HalStatus::OK),
          rawValue_(0),
          lastMode_(Hx710bMode::DIFF_10HZ),
          readCount_(0U) {}

    HalStatus init(PinNumber doutPin, PinNumber sckPin) override {
        if (failInit_ || doutPin < 0 || sckPin < 0 || doutPin == sckPin) {
            initialized_ = false;
            return failInit_ ? HalStatus::BUS_ERROR : HalStatus::INVALID_ARG;
        }
        doutPin_     = doutPin;
        sckPin_      = sckPin;
        initialized_ = true;
        poweredDown_ = false;
        return HalStatus::OK;
    }

    bool isInitialized() const override { return initialized_; }
    bool isDataReady() const override { return initialized_ && !poweredDown_ && dataReady_; }

    HalStatus readRaw24(Hx710bMode mode, int32_t& outSigned24) override {
        ++readCount_;
        lastMode_ = mode;
        if (!initialized_) {
            return HalStatus::NOT_INITIALIZED;
        }
        if (poweredDown_) {
            return HalStatus::UNAVAILABLE;
        }
        if (injectedError_ != HalStatus::OK) {
            return injectedError_;
        }
        if (!dataReady_) {
            return HalStatus::TIMEOUT;
        }
        outSigned24 = rawValue_;
        return HalStatus::OK;
    }

    HalStatus powerDown() override {
        poweredDown_ = true;
        return HalStatus::OK;
    }

    HalStatus wakeUp() override {
        poweredDown_ = false;
        return HalStatus::OK;
    }

    void setFailInit(bool fail) { failInit_ = fail; }
    void setDataReady(bool ready) { dataReady_ = ready; }
    void setRawValue(int32_t raw) { rawValue_ = raw; }
    void setError(HalStatus err) { injectedError_ = err; }

    PinNumber getDoutPin() const { return doutPin_; }
    PinNumber getSckPin() const { return sckPin_; }
    Hx710bMode getLastMode() const { return lastMode_; }
    uint32_t getReadCount() const { return readCount_; }
    bool isPoweredDown() const { return poweredDown_; }

private:
    PinNumber  doutPin_;
    PinNumber  sckPin_;
    bool       initialized_;
    bool       failInit_;
    bool       dataReady_;
    bool       poweredDown_;
    HalStatus  injectedError_;
    int32_t    rawValue_;
    Hx710bMode lastMode_;
    uint32_t   readCount_;
};

class MockI2cBus : public II2cBus {
public:
    MockI2cBus()
        : sdaPin_(kPinUnassigned),
          sclPin_(kPinUnassigned),
          frequencyHz_(0UL),
          timeoutMs_(0U),
          initialized_(false),
          failInit_(false),
          busFault_(HalStatus::OK),
          probeCount_(0U),
          recoverCount_(0U) {
        memset(presentDevices_, 0, sizeof(presentDevices_));
    }

    HalStatus init(PinNumber sdaPin, PinNumber sclPin,
                   uint32_t frequencyHz, uint16_t timeoutMs) override {
        if (failInit_) {
            initialized_ = false;
            return HalStatus::BUS_ERROR;
        }
        sdaPin_      = sdaPin;
        sclPin_      = sclPin;
        frequencyHz_ = frequencyHz;
        timeoutMs_   = timeoutMs;
        initialized_ = true;
        return HalStatus::OK;
    }

    HalStatus probe(uint8_t address7Bit) override {
        ++probeCount_;
        if (!initialized_) {
            return HalStatus::NOT_INITIALIZED;
        }
        if (busFault_ != HalStatus::OK) {
            return busFault_;
        }
        if (address7Bit < 128U && presentDevices_[address7Bit]) {
            return HalStatus::OK;
        }
        return HalStatus::NACK;
    }

    bool isInitialized() const override { return initialized_; }
    uint32_t getFrequencyHz() const override { return frequencyHz_; }
    uint16_t getTimeoutMs() const override { return timeoutMs_; }

    HalStatus recoverBus() override {
        ++recoverCount_;
        if (failInit_) {
            return HalStatus::BUS_ERROR;
        }
        busFault_ = HalStatus::OK;
        return HalStatus::OK;
    }

    void setDevicePresent(uint8_t address7Bit, bool present) {
        if (address7Bit < 128U) {
            presentDevices_[address7Bit] = present;
        }
    }

    void setFailInit(bool fail) { failInit_ = fail; }
    void setBusFault(HalStatus fault) { busFault_ = fault; }

    PinNumber getSdaPin() const { return sdaPin_; }
    PinNumber getSclPin() const { return sclPin_; }
    uint32_t getProbeCount() const { return probeCount_; }
    uint32_t getRecoverCount() const { return recoverCount_; }

private:
    PinNumber sdaPin_;
    PinNumber sclPin_;
    uint32_t  frequencyHz_;
    uint16_t  timeoutMs_;
    bool      initialized_;
    bool      failInit_;
    HalStatus busFault_;
    bool      presentDevices_[128];
    uint32_t  probeCount_;
    uint32_t  recoverCount_;
};

class MockWatchdog : public IWatchdog {
public:
    MockWatchdog() : enabled_(false), timeoutSec_(0UL), feedCount_(0U) {}

    HalStatus init(uint32_t timeoutSec) override {
        timeoutSec_ = timeoutSec;
        enabled_    = (timeoutSec > 0UL);
        return enabled_ ? HalStatus::OK : HalStatus::INVALID_ARG;
    }

    void feed() override {
        if (enabled_) {
            ++feedCount_;
        }
    }

    bool isEnabled() const override { return enabled_; }
    uint32_t getTimeoutSec() const { return timeoutSec_; }
    uint32_t getFeedCount() const { return feedCount_; }

private:
    bool     enabled_;
    uint32_t timeoutSec_;
    uint32_t feedCount_;
};

}  // namespace hal
}  // namespace tankview

#endif  // TANKVIEW_MOCK_BOARD_HAL_H
