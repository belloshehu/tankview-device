#include "HardwareCapabilityRegistry.h"

#include "board_config.h"

namespace tankview {
namespace hal {

HardwareCapabilityRegistry::HardwareCapabilityRegistry() : count_(0U) {}

void HardwareCapabilityRegistry::registerDefaults() {
    count_ = 0U;

    const CapabilityStatus relayInitStatus =
        (board_config::PUMP_RELAY_PIN == board_config::PIN_UNASSIGNED)
            ? CapabilityStatus::NOT_CONFIGURED
            : CapabilityStatus::PENDING_INIT;

    const CapabilityStatus reedStatus =
        (board_config::REED_SENSOR_PIN == board_config::PIN_UNASSIGNED)
            ? CapabilityStatus::NOT_CONFIGURED
            : CapabilityStatus::PENDING_INIT;

    const CapabilityStatus floatStatus =
        (board_config::FLOAT_SWITCH_PIN == board_config::PIN_UNASSIGNED)
            ? CapabilityStatus::NOT_CONFIGURED
            : CapabilityStatus::PENDING_INIT;

    const CapabilityStatus pressureStatus =
        (board_config::PRESSURE_CLK_PIN == board_config::PIN_UNASSIGNED ||
         board_config::PRESSURE_DATA_PIN == board_config::PIN_UNASSIGNED)
            ? CapabilityStatus::NOT_CONFIGURED
            : CapabilityStatus::PENDING_INIT;

    registerCapability({CapabilityId::PUMP_RELAY, "PumpRelay", "GPIO25(FailSafe-OFF)", true,
                        relayInitStatus, HalStatus::OK, 0U});
    registerCapability({CapabilityId::I2C_LCD_BUS, "LcdI2cBus", "I2C(SDA21/SCL22@100k)", false,
                        CapabilityStatus::PENDING_INIT, HalStatus::OK, 0U});
    registerCapability({CapabilityId::GRAPHICAL_LCD_ST7567, "Surenoo_ST7567_128x64",
                        "I2C(ST7567-128x64)", false, CapabilityStatus::PENDING_INIT,
                        HalStatus::OK, 0U});
    registerCapability({CapabilityId::BUTTON_SW1, "Button_SW1", "GPIO26", false,
                        CapabilityStatus::PENDING_INIT, HalStatus::OK, 0U});
    registerCapability({CapabilityId::BUTTON_SW2, "Button_SW2", "GPIO27", false,
                        CapabilityStatus::PENDING_INIT, HalStatus::OK, 0U});
    registerCapability({CapabilityId::RESISTIVE_REED_ADC, "ResistiveReed", "ADC1(GPIO36)", false,
                        reedStatus, HalStatus::OK, 0U});
    registerCapability({CapabilityId::FLOAT_SWITCH_INPUT, "FloatSwitch", "GPIO39(ExtPull)", false,
                        floatStatus, HalStatus::OK, 0U});
    registerCapability({CapabilityId::PRESSURE_SENSOR_BUS, "PressureHX710B",
                        "ClockedSerial(DOUT34/SCK23)", false, pressureStatus,
                        HalStatus::OK, 0U});
    registerCapability({CapabilityId::OVERFLOW_INTERLOCK, "OverflowInterlock", "GPIO(TBD)", true,
                        CapabilityStatus::NOT_CONFIGURED, HalStatus::OK, 0U});
    registerCapability({CapabilityId::CONTACTOR_FEEDBACK, "ContactorFeedback", "GPIO(TBD)", false,
                        CapabilityStatus::NOT_CONFIGURED, HalStatus::OK, 0U});
    registerCapability({CapabilityId::FLOW_INLET, "InletFlowMeter", "PCNT(TBD)", false,
                        CapabilityStatus::NOT_CONFIGURED, HalStatus::OK, 0U});
    registerCapability({CapabilityId::FLOW_OUTLET, "OutletFlowMeter", "PCNT(TBD)", false,
                        CapabilityStatus::NOT_CONFIGURED, HalStatus::OK, 0U});
    registerCapability({CapabilityId::AC_VOLTAGE_MONITOR, "AcVoltageMonitor", "ADC1/ExtADC(TBD)",
                        false, CapabilityStatus::NOT_CONFIGURED, HalStatus::OK, 0U});
    registerCapability({CapabilityId::AC_CURRENT_MONITOR, "AcCurrentMonitor", "ADC1/ExtADC(TBD)",
                        false, CapabilityStatus::NOT_CONFIGURED, HalStatus::OK, 0U});
    registerCapability({CapabilityId::TEMP_SENSOR, "TemperatureSensor", "1Wire/ADC(TBD)", false,
                        CapabilityStatus::NOT_CONFIGURED, HalStatus::OK, 0U});
    registerCapability({CapabilityId::LEAK_SENSOR, "LeakageSensor", "GPIO(TBD)", false,
                        CapabilityStatus::NOT_CONFIGURED, HalStatus::OK, 0U});
    registerCapability({CapabilityId::SOURCE_LEVEL_SENSOR, "SourceWaterSensor", "GPIO(TBD)", false,
                        CapabilityStatus::NOT_CONFIGURED, HalStatus::OK, 0U});
    registerCapability({CapabilityId::EXTERNAL_ADC, "ExternalAdc", "I2C(TBD)", false,
                        CapabilityStatus::NOT_CONFIGURED, HalStatus::OK, 0U});
    registerCapability({CapabilityId::EXTERNAL_RTC, "ExternalRtc", "I2C(TBD)", false,
                        CapabilityStatus::NOT_CONFIGURED, HalStatus::OK, 0U});
    registerCapability({CapabilityId::EXTERNAL_FRAM, "ExternalFram", "I2C(TBD)", false,
                        CapabilityStatus::NOT_CONFIGURED, HalStatus::OK, 0U});
    registerCapability({CapabilityId::GPIO_EXPANDER, "GpioExpander", "I2C(TBD)", false,
                        CapabilityStatus::NOT_CONFIGURED, HalStatus::OK, 0U});
    registerCapability({CapabilityId::RS485_MODBUS_BUS, "Rs485Modbus", "UART(TBD)", false,
                        CapabilityStatus::NOT_CONFIGURED, HalStatus::OK, 0U});
    registerCapability({CapabilityId::BUZZER, "Buzzer", "GPIO13", false,
                        CapabilityStatus::PENDING_INIT, HalStatus::OK, 0U});
    registerCapability({CapabilityId::RED_LED, "RedLed", "GPIO33", false,
                        CapabilityStatus::PENDING_INIT, HalStatus::OK, 0U});
    registerCapability({CapabilityId::GREEN_LED, "GreenLed", "GPIO32", false,
                        CapabilityStatus::PENDING_INIT, HalStatus::OK, 0U});
    registerCapability({CapabilityId::LORA_EXPANSION, "LoRaRadio", "SPI(Optional)", false,
                        CapabilityStatus::NOT_CONFIGURED, HalStatus::OK, 0U});
}

bool HardwareCapabilityRegistry::registerCapability(const HardwareCapability& capability) {
    HardwareCapability* existing = findMutable(capability.id);
    if (existing != nullptr) {
        *existing = capability;
        return true;
    }
    if (count_ >= app_config::MAX_HARDWARE_CAPABILITIES) {
        return false;
    }
    entries_[count_++] = capability;
    return true;
}

bool HardwareCapabilityRegistry::setStatus(CapabilityId id, CapabilityStatus status,
                                           HalStatus error) {
    HardwareCapability* cap = findMutable(id);
    if (cap == nullptr) {
        return false;
    }
    cap->status    = status;
    cap->lastError = error;
    if (status == CapabilityStatus::FAILED || status == CapabilityStatus::DEGRADED) {
        ++cap->errorCount;
    }
    return true;
}

bool HardwareCapabilityRegistry::recordFailure(CapabilityId id, HalStatus error) {
    return setStatus(id, CapabilityStatus::FAILED, error);
}

const HardwareCapability* HardwareCapabilityRegistry::find(CapabilityId id) const {
    for (size_t i = 0; i < count_; ++i) {
        if (entries_[i].id == id) {
            return &entries_[i];
        }
    }
    return nullptr;
}

HardwareCapability* HardwareCapabilityRegistry::findMutable(CapabilityId id) {
    for (size_t i = 0; i < count_; ++i) {
        if (entries_[i].id == id) {
            return &entries_[i];
        }
    }
    return nullptr;
}

CapabilityStatus HardwareCapabilityRegistry::getStatus(CapabilityId id) const {
    const HardwareCapability* cap = find(id);
    return (cap != nullptr) ? cap->status : CapabilityStatus::NOT_CONFIGURED;
}

bool HardwareCapabilityRegistry::isAvailable(CapabilityId id) const {
    return getStatus(id) == CapabilityStatus::AVAILABLE;
}

const HardwareCapability* HardwareCapabilityRegistry::at(size_t index) const {
    if (index >= count_) {
        return nullptr;
    }
    return &entries_[index];
}

size_t HardwareCapabilityRegistry::countCriticalFailures() const {
    size_t failures = 0U;
    for (size_t i = 0; i < count_; ++i) {
        if (entries_[i].critical && entries_[i].status == CapabilityStatus::FAILED) {
            ++failures;
        }
    }
    return failures;
}

size_t HardwareCapabilityRegistry::countOptionalFailures() const {
    size_t failures = 0U;
    for (size_t i = 0; i < count_; ++i) {
        if (!entries_[i].critical && entries_[i].status == CapabilityStatus::FAILED) {
            ++failures;
        }
    }
    return failures;
}

}  // namespace hal
}  // namespace tankview
