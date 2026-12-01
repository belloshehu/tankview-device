#ifndef TANKVIEW_HAL_INTERFACES_H
#define TANKVIEW_HAL_INTERFACES_H

#include <stddef.h>
#include <stdint.h>

#include "HalTypes.h"

namespace tankview {
namespace hal {

class IClock {
public:
    virtual ~IClock() = default;
    virtual TimeMs millis() const = 0;
    virtual TimeUs micros() const = 0;
};

class IGpio {
public:
    virtual ~IGpio() = default;
    virtual HalStatus configure(PinNumber pin, PinMode mode) = 0;
    virtual bool read(PinNumber pin) const = 0;
    virtual HalStatus write(PinNumber pin, bool level) = 0;
};

// Fail-safe relay abstraction: MUST default to OFF on construction/init/fault.
class IRelay {
public:
    virtual ~IRelay() = default;
    virtual HalStatus initSafeOff() = 0;
    virtual HalStatus setEnergized(bool energized) = 0;
    virtual void forceOff() = 0;
    virtual bool isEnergized() const = 0;
    virtual bool isConfigured() const = 0;
    virtual bool isSafetyLockedOff() const = 0;
};

// Calibrated analog input abstraction (ADC1 on ESP32 for Wi-Fi compatibility).
class IAdc {
public:
    virtual ~IAdc() = default;
    virtual HalStatus init() = 0;
    virtual bool isAvailable() const = 0;
    virtual HalStatus readRaw(uint8_t channelOrPin, int32_t& outRaw) = 0;
    virtual HalStatus readMillivolts(uint8_t channelOrPin, float& outMv) = 0;
    virtual int32_t getMaxRawValue() const { return 4095; }
    virtual float getReferenceMillivolts() const { return 3300.0f; }
};

// Dedicated clocked serial ADC interface for HX710B pressure bridge (NOT I2C).
// HX710B pulse modes after 24 data bits:
//   1 extra pulse (25 total): Differential input (pressure), 10 Hz
//   2 extra pulses (26 total): DVDD-AVDD difference, 40 Hz
//   3 extra pulses (27 total): Differential input (pressure), 40 Hz
enum class Hx710bMode : uint8_t {
    DIFF_10HZ       = 1,  // 25 total clock pulses
    DVDD_AVDD_40HZ  = 2,  // 26 total clock pulses (HX710B-specific)
    DIFF_40HZ       = 3   // 27 total clock pulses
};

class IHx710Bus {
public:
    virtual ~IHx710Bus() = default;
    virtual HalStatus init(PinNumber doutPin, PinNumber sckPin) = 0;
    virtual bool isInitialized() const = 0;
    // Non-blocking data-ready check (DOUT == LOW when conversion result is ready).
    virtual bool isDataReady() const = 0;
    // Shifts 24-bit signed two's complement reading and applies mode clock pulses.
    virtual HalStatus readRaw24(Hx710bMode mode, int32_t& outSigned24) = 0;
    virtual HalStatus powerDown() = 0;
    virtual HalStatus wakeUp() = 0;
};

class II2cBus {
public:
    virtual ~II2cBus() = default;
    virtual HalStatus init(PinNumber sdaPin, PinNumber sclPin,
                           uint32_t frequencyHz, uint16_t timeoutMs) = 0;
    virtual HalStatus probe(uint8_t address7Bit) = 0;
    virtual bool isInitialized() const = 0;
    virtual uint32_t getFrequencyHz() const = 0;
    virtual uint16_t getTimeoutMs() const = 0;
    virtual HalStatus recoverBus() = 0;
};

class IPulseCounter {
public:
    virtual ~IPulseCounter() = default;
    virtual HalStatus init(PinNumber pin) = 0;
    virtual uint32_t readCount() const = 0;
    virtual uint32_t readAndReset() = 0;
};

class IWatchdog {
public:
    virtual ~IWatchdog() = default;
    virtual HalStatus init(uint32_t timeoutSec) = 0;
    virtual void feed() = 0;
    virtual bool isEnabled() const = 0;
};

// Generic contract for optional peripherals whose failure MUST NOT block critical operation.
class IOptionalPeripheral {
public:
    virtual ~IOptionalPeripheral() = default;
    virtual bool init() = 0;
    virtual bool isAvailable() const = 0;
    virtual const char* getName() const = 0;
};

}  // namespace hal
}  // namespace tankview

#endif  // TANKVIEW_HAL_INTERFACES_H
