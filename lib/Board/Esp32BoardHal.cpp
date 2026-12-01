#ifdef ARDUINO

#include "Esp32BoardHal.h"

#include <Arduino.h>
#include <Wire.h>
#include <esp_task_wdt.h>

#include "board_config.h"

namespace tankview {
namespace hal {

TimeMs Esp32Clock::millis() const {
    return static_cast<TimeMs>(::millis());
}

TimeUs Esp32Clock::micros() const {
    return static_cast<TimeUs>(::micros());
}

HalStatus Esp32Gpio::configure(PinNumber pin, PinMode mode) {
    if (pin < 0 || board_config::isEsp32FlashPin(pin)) {
        return HalStatus::INVALID_ARG;
    }
    if (board_config::isEsp32InputOnlyPin(pin) && mode == PinMode::GPIO_OUTPUT) {
        return HalStatus::INVALID_ARG;
    }
    switch (mode) {
        case PinMode::GPIO_INPUT_FLOATING:
            pinMode(static_cast<uint8_t>(pin), INPUT);
            break;
        case PinMode::GPIO_INPUT_PULLUP:
            // ESP32 GPIO34-39 have no internal pull-up; caller must provide external resistor.
            pinMode(static_cast<uint8_t>(pin),
                    board_config::isEsp32InputOnlyPin(pin) ? INPUT : INPUT_PULLUP);
            break;
        case PinMode::GPIO_INPUT_PULLDOWN:
            pinMode(static_cast<uint8_t>(pin),
                    board_config::isEsp32InputOnlyPin(pin) ? INPUT : INPUT_PULLDOWN);
            break;
        case PinMode::GPIO_OUTPUT:
            pinMode(static_cast<uint8_t>(pin), OUTPUT);
            break;
        default:
            return HalStatus::INVALID_ARG;
    }
    return HalStatus::OK;
}

bool Esp32Gpio::read(PinNumber pin) const {
    if (pin < 0) {
        return false;
    }
    return digitalRead(static_cast<uint8_t>(pin)) == HIGH;
}

HalStatus Esp32Gpio::write(PinNumber pin, bool level) {
    if (pin < 0 || board_config::isEsp32FlashPin(pin) ||
        board_config::isEsp32InputOnlyPin(pin)) {
        return HalStatus::INVALID_ARG;
    }
    digitalWrite(static_cast<uint8_t>(pin), level ? HIGH : LOW);
    return HalStatus::OK;
}

Esp32Relay::Esp32Relay(PinNumber pin, bool activeHigh, bool safetyLockedOff)
    : pin_(pin),
      activeHigh_(activeHigh),
      safetyLockedOff_(safetyLockedOff),
      initialized_(false),
      energized_(false) {}

void Esp32Relay::driveHardwareOff() {
    energized_ = false;
    if (pin_ != kPinUnassigned && pin_ >= 0 && !board_config::isEsp32FlashPin(pin_) &&
        !board_config::isEsp32InputOnlyPin(pin_)) {
        digitalWrite(static_cast<uint8_t>(pin_), activeHigh_ ? LOW : HIGH);
    }
}

HalStatus Esp32Relay::initSafeOff() {
    energized_ = false;
    if (pin_ == kPinUnassigned) {
        initialized_ = true;
        return HalStatus::NOT_CONFIGURED;
    }
    if (pin_ < 0 || board_config::isEsp32FlashPin(pin_) ||
        board_config::isEsp32InputOnlyPin(pin_)) {
        initialized_ = false;
        return HalStatus::INVALID_ARG;
    }
    // Pre-write OFF level before switching pin direction to OUTPUT to avoid boot glitch.
    digitalWrite(static_cast<uint8_t>(pin_), activeHigh_ ? LOW : HIGH);
    pinMode(static_cast<uint8_t>(pin_), OUTPUT);
    driveHardwareOff();
    initialized_ = true;
    return HalStatus::OK;
}

HalStatus Esp32Relay::setEnergized(bool energized) {
    if (!energized) {
        forceOff();
        return HalStatus::OK;
    }
    if (safetyLockedOff_) {
        forceOff();
        return HalStatus::SAFETY_LOCKED;
    }
    if (pin_ == kPinUnassigned) {
        forceOff();
        return HalStatus::NOT_CONFIGURED;
    }
    if (!initialized_) {
        forceOff();
        return HalStatus::NOT_INITIALIZED;
    }
    digitalWrite(static_cast<uint8_t>(pin_), activeHigh_ ? HIGH : LOW);
    energized_ = true;
    return HalStatus::OK;
}

void Esp32Relay::forceOff() {
    driveHardwareOff();
}

Esp32Adc::Esp32Adc() : initialized_(false) {}

HalStatus Esp32Adc::init() {
    analogReadResolution(12);
    analogSetAttenuation(ADC_11db);
    initialized_ = true;
    return HalStatus::OK;
}

HalStatus Esp32Adc::readRaw(uint8_t channelOrPin, int32_t& outRaw) {
    if (!initialized_) {
        return HalStatus::NOT_INITIALIZED;
    }
    const int8_t pin = static_cast<int8_t>(channelOrPin);
    if (!board_config::isEsp32Adc1Pin(pin)) {
        return HalStatus::INVALID_ARG;
    }
    outRaw = static_cast<int32_t>(analogRead(channelOrPin));
    return HalStatus::OK;
}

HalStatus Esp32Adc::readMillivolts(uint8_t channelOrPin, float& outMv) {
    if (!initialized_) {
        return HalStatus::NOT_INITIALIZED;
    }
    const int8_t pin = static_cast<int8_t>(channelOrPin);
    if (!board_config::isEsp32Adc1Pin(pin)) {
        return HalStatus::INVALID_ARG;
    }
    analogSetPinAttenuation(channelOrPin, ADC_11db);
    outMv = static_cast<float>(analogReadMilliVolts(channelOrPin));
    return HalStatus::OK;
}

Esp32Hx710Bus::Esp32Hx710Bus()
    : doutPin_(kPinUnassigned),
      sckPin_(kPinUnassigned),
      initialized_(false),
      poweredDown_(false),
      mux_(portMUX_INITIALIZER_UNLOCKED) {}

HalStatus Esp32Hx710Bus::init(PinNumber doutPin, PinNumber sckPin) {
    if (doutPin < 0 || sckPin < 0 || doutPin == sckPin ||
        board_config::isEsp32FlashPin(doutPin) || board_config::isEsp32FlashPin(sckPin) ||
        board_config::isEsp32InputOnlyPin(sckPin)) {
        initialized_ = false;
        return HalStatus::INVALID_ARG;
    }
    doutPin_ = doutPin;
    sckPin_  = sckPin;

    pinMode(static_cast<uint8_t>(doutPin_), INPUT);
    digitalWrite(static_cast<uint8_t>(sckPin_), LOW);
    pinMode(static_cast<uint8_t>(sckPin_), OUTPUT);
    digitalWrite(static_cast<uint8_t>(sckPin_), LOW);

    initialized_ = true;
    poweredDown_ = false;
    return HalStatus::OK;
}

bool Esp32Hx710Bus::isDataReady() const {
    if (!initialized_ || poweredDown_) {
        return false;
    }
    return digitalRead(static_cast<uint8_t>(doutPin_)) == LOW;
}

HalStatus Esp32Hx710Bus::readRaw24(Hx710bMode mode, int32_t& outSigned24) {
    if (!initialized_) {
        return HalStatus::NOT_INITIALIZED;
    }
    if (poweredDown_) {
        return HalStatus::UNAVAILABLE;
    }
    if (!isDataReady()) {
        return HalStatus::TIMEOUT;
    }

    uint32_t raw = 0UL;
    const uint8_t extraPulses = static_cast<uint8_t>(mode);
    if (extraPulses < 1U || extraPulses > 3U) {
        return HalStatus::INVALID_ARG;
    }

    // Shift 24 data bits MSB-first. Guard each short ~2 us SCK pulse with a critical
    // section so preemption cannot stretch SCK HIGH past 60 us (HX710B power-down).
    for (uint8_t bit = 0U; bit < 24U; ++bit) {
        portENTER_CRITICAL(&mux_);
        digitalWrite(static_cast<uint8_t>(sckPin_), HIGH);
        delayMicroseconds(1);
        const int level = digitalRead(static_cast<uint8_t>(doutPin_));
        digitalWrite(static_cast<uint8_t>(sckPin_), LOW);
        portEXIT_CRITICAL(&mux_);
        delayMicroseconds(1);
        raw = (raw << 1U) | (level == HIGH ? 1UL : 0UL);
    }

    // Apply 1..3 extra clock pulses to select HX710B next-conversion mode.
    for (uint8_t p = 0U; p < extraPulses; ++p) {
        portENTER_CRITICAL(&mux_);
        digitalWrite(static_cast<uint8_t>(sckPin_), HIGH);
        delayMicroseconds(1);
        digitalWrite(static_cast<uint8_t>(sckPin_), LOW);
        portEXIT_CRITICAL(&mux_);
        delayMicroseconds(1);
    }

    // Sign-extend 24-bit two's complement value into 32-bit signed int.
    if ((raw & 0x00800000UL) != 0UL) {
        raw |= 0xFF000000UL;
    }
    outSigned24 = static_cast<int32_t>(raw);
    return HalStatus::OK;
}

HalStatus Esp32Hx710Bus::powerDown() {
    if (!initialized_) {
        return HalStatus::NOT_INITIALIZED;
    }
    digitalWrite(static_cast<uint8_t>(sckPin_), HIGH);
    delayMicroseconds(70);  // > 60 us enters HX710B power-down mode
    poweredDown_ = true;
    return HalStatus::OK;
}

HalStatus Esp32Hx710Bus::wakeUp() {
    if (!initialized_) {
        return HalStatus::NOT_INITIALIZED;
    }
    digitalWrite(static_cast<uint8_t>(sckPin_), LOW);
    poweredDown_ = false;
    return HalStatus::OK;
}

Esp32I2cBus::Esp32I2cBus()
    : sdaPin_(kPinUnassigned),
      sclPin_(kPinUnassigned),
      frequencyHz_(0UL),
      timeoutMs_(0U),
      initialized_(false) {}

HalStatus Esp32I2cBus::init(PinNumber sdaPin, PinNumber sclPin,
                            uint32_t frequencyHz, uint16_t timeoutMs) {
    if (sdaPin < 0 || sclPin < 0 || sdaPin == sclPin ||
        board_config::isEsp32FlashPin(sdaPin) || board_config::isEsp32FlashPin(sclPin) ||
        frequencyHz == 0UL) {
        initialized_ = false;
        return HalStatus::INVALID_ARG;
    }

    sdaPin_      = sdaPin;
    sclPin_      = sclPin;
    frequencyHz_ = frequencyHz;
    timeoutMs_   = (timeoutMs == 0U) ? board_config::I2C_TIMEOUT_MS : timeoutMs;

    if (!Wire.begin(static_cast<int>(sdaPin_), static_cast<int>(sclPin_), frequencyHz_)) {
        initialized_ = false;
        return HalStatus::BUS_ERROR;
    }
    Wire.setClock(frequencyHz_);
    Wire.setTimeOut(timeoutMs_);
    initialized_ = true;
    return HalStatus::OK;
}

HalStatus Esp32I2cBus::probe(uint8_t address7Bit) {
    if (!initialized_) {
        return HalStatus::NOT_INITIALIZED;
    }
    if (address7Bit < 0x08U || address7Bit > 0x77U) {
        return HalStatus::INVALID_ARG;
    }
    Wire.beginTransmission(address7Bit);
    const uint8_t err = Wire.endTransmission(true);
    if (err == 0U) {
        return HalStatus::OK;
    }
    if (err == 2U || err == 3U) {
        return HalStatus::NACK;
    }
    if (err == 5U) {
        return HalStatus::TIMEOUT;
    }
    return HalStatus::BUS_ERROR;
}

HalStatus Esp32I2cBus::recoverBus() {
    if (sdaPin_ < 0 || sclPin_ < 0) {
        return HalStatus::NOT_CONFIGURED;
    }
    Wire.end();
    pinMode(static_cast<uint8_t>(sdaPin_), INPUT_PULLUP);
    pinMode(static_cast<uint8_t>(sclPin_), OUTPUT);
    for (uint8_t i = 0; i < 9U; ++i) {
        digitalWrite(static_cast<uint8_t>(sclPin_), LOW);
        delayMicroseconds(10);
        digitalWrite(static_cast<uint8_t>(sclPin_), HIGH);
        delayMicroseconds(10);
    }
    return init(sdaPin_, sclPin_, frequencyHz_, timeoutMs_);
}

Esp32Watchdog::Esp32Watchdog() : enabled_(false) {}

HalStatus Esp32Watchdog::init(uint32_t timeoutSec) {
    if (timeoutSec == 0UL) {
        return HalStatus::INVALID_ARG;
    }
    const esp_err_t err = esp_task_wdt_init(timeoutSec, true);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        enabled_ = false;
        return HalStatus::BUS_ERROR;
    }
    const esp_err_t addErr = esp_task_wdt_add(nullptr);
    if (addErr != ESP_OK && addErr != ESP_ERR_INVALID_ARG) {
        enabled_ = false;
        return HalStatus::BUS_ERROR;
    }
    enabled_ = true;
    return HalStatus::OK;
}

void Esp32Watchdog::feed() {
    if (enabled_) {
        esp_task_wdt_reset();
    }
}

}  // namespace hal
}  // namespace tankview

#endif  // ARDUINO
