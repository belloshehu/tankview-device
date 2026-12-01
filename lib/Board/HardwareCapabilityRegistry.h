#ifndef TANKVIEW_HARDWARE_CAPABILITY_REGISTRY_H
#define TANKVIEW_HARDWARE_CAPABILITY_REGISTRY_H

#include <stddef.h>
#include <stdint.h>

#include "HalTypes.h"
#include "app_config.h"

namespace tankview {
namespace hal {

enum class CapabilityId : uint8_t {
    PUMP_RELAY = 0,
    I2C_LCD_BUS,
    GRAPHICAL_LCD_ST7567,
    BUTTON_SW1,
    BUTTON_SW2,
    RESISTIVE_REED_ADC,
    FLOAT_SWITCH_INPUT,
    PRESSURE_SENSOR_BUS,
    OVERFLOW_INTERLOCK,
    CONTACTOR_FEEDBACK,
    FLOW_INLET,
    FLOW_OUTLET,
    AC_VOLTAGE_MONITOR,
    AC_CURRENT_MONITOR,
    TEMP_SENSOR,
    LEAK_SENSOR,
    SOURCE_LEVEL_SENSOR,
    EXTERNAL_ADC,
    EXTERNAL_RTC,
    EXTERNAL_FRAM,
    GPIO_EXPANDER,
    RS485_MODBUS_BUS,
    BUZZER,
    RED_LED,
    GREEN_LED,
    STATUS_LEDS,
    LORA_EXPANSION
};

enum class CapabilityStatus : uint8_t {
    NOT_CONFIGURED = 0,
    PENDING_INIT,
    AVAILABLE,
    DEGRADED,
    FAILED,
    CAP_DISABLED
};

struct HardwareCapability {
    CapabilityId     id;
    const char*      name;
    const char*      busOrInterface;
    bool             critical;
    CapabilityStatus status;
    HalStatus        lastError;
    uint32_t         errorCount;
};

// Static, zero-heap registry of TankView 2.0 board capabilities and live peripheral health.
class HardwareCapabilityRegistry {
public:
    HardwareCapabilityRegistry();

    void registerDefaults();
    bool registerCapability(const HardwareCapability& capability);
    bool setStatus(CapabilityId id, CapabilityStatus status, HalStatus error = HalStatus::OK);
    bool recordFailure(CapabilityId id, HalStatus error);

    const HardwareCapability* find(CapabilityId id) const;
    CapabilityStatus getStatus(CapabilityId id) const;
    bool isAvailable(CapabilityId id) const;

    size_t count() const { return count_; }
    const HardwareCapability* at(size_t index) const;

    size_t countCriticalFailures() const;
    size_t countOptionalFailures() const;

private:
    HardwareCapability* findMutable(CapabilityId id);

    HardwareCapability entries_[app_config::MAX_HARDWARE_CAPABILITIES];
    size_t             count_;
};

}  // namespace hal
}  // namespace tankview

#endif  // TANKVIEW_HARDWARE_CAPABILITY_REGISTRY_H
