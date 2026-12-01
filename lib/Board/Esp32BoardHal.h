#ifndef TANKVIEW_ESP32_BOARD_HAL_H
#define TANKVIEW_ESP32_BOARD_HAL_H

#ifdef ARDUINO

#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>

#include "HalInterfaces.h"

namespace tankview {
namespace hal {

class Esp32Clock : public IClock {
public:
    TimeMs millis() const override;
    TimeUs micros() const override;
};

class Esp32Gpio : public IGpio {
public:
    HalStatus configure(PinNumber pin, PinMode mode) override;
    bool read(PinNumber pin) const override;
    HalStatus write(PinNumber pin, bool level) override;
};

// Fail-safe ESP32 relay driver.
// Phase 2 & Phase 3 enforce safetyLockedOff=true so pump stays strictly OFF.
class Esp32Relay : public IRelay {
public:
    Esp32Relay(PinNumber pin, bool activeHigh, bool safetyLockedOff = true);

    HalStatus initSafeOff() override;
    HalStatus setEnergized(bool energized) override;
    void forceOff() override;
    bool isEnergized() const override { return energized_; }
    bool isConfigured() const override { return pin_ != kPinUnassigned; }
    bool isSafetyLockedOff() const override { return safetyLockedOff_; }

private:
    void driveHardwareOff();

    PinNumber pin_;
    bool      activeHigh_;
    bool      safetyLockedOff_;
    bool      initialized_;
    bool      energized_;
};

// Calibrated ESP32 ADC1 driver (GPIO32-39 only — Wi-Fi safe).
// Uses Arduino-ESP32 eFuse-calibrated analogReadMilliVolts() with 11 dB attenuation.
class Esp32Adc : public IAdc {
public:
    Esp32Adc();

    HalStatus init() override;
    bool isAvailable() const override { return initialized_; }
    HalStatus readRaw(uint8_t channelOrPin, int32_t& outRaw) override;
    HalStatus readMillivolts(uint8_t channelOrPin, float& outMv) override;

private:
    bool initialized_;
};

// Dedicated clocked serial interface for HX710B 24-bit pressure bridge ADC (GPIO34/GPIO23).
// Completely independent of LCD I2C (GPIO21/GPIO22).
class Esp32Hx710Bus : public IHx710Bus {
public:
    Esp32Hx710Bus();

    HalStatus init(PinNumber doutPin, PinNumber sckPin) override;
    bool isInitialized() const override { return initialized_; }
    bool isDataReady() const override;
    HalStatus readRaw24(Hx710bMode mode, int32_t& outSigned24) override;
    HalStatus powerDown() override;
    HalStatus wakeUp() override;

private:
    PinNumber    doutPin_;
    PinNumber    sckPin_;
    bool         initialized_;
    bool         poweredDown_;
    portMUX_TYPE mux_;
};

// Bounded-timeout ESP32 hardware I2C driver dedicated to LCD bus (GPIO21/GPIO22 @ 100 kHz).
class Esp32I2cBus : public II2cBus {
public:
    Esp32I2cBus();

    HalStatus init(PinNumber sdaPin, PinNumber sclPin,
                   uint32_t frequencyHz, uint16_t timeoutMs) override;
    HalStatus probe(uint8_t address7Bit) override;
    bool isInitialized() const override { return initialized_; }
    uint32_t getFrequencyHz() const override { return frequencyHz_; }
    uint16_t getTimeoutMs() const override { return timeoutMs_; }
    HalStatus recoverBus() override;

private:
    PinNumber sdaPin_;
    PinNumber sclPin_;
    uint32_t  frequencyHz_;
    uint16_t  timeoutMs_;
    bool      initialized_;
};

class Esp32Watchdog : public IWatchdog {
public:
    Esp32Watchdog();

    HalStatus init(uint32_t timeoutSec) override;
    void feed() override;
    bool isEnabled() const override { return enabled_; }

private:
    bool enabled_;
};

}  // namespace hal
}  // namespace tankview

#endif  // ARDUINO
#endif  // TANKVIEW_ESP32_BOARD_HAL_H
