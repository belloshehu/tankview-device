#ifdef ARDUINO

#include "Esp32SystemHealthProvider.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_system.h>

namespace tankview {
namespace syshealth {

SystemResetReason Esp32SystemHealthProvider::getResetReason() const {
    const esp_reset_reason_t r = esp_reset_reason();
    switch (r) {
        case ESP_RST_POWERON:
            return SystemResetReason::POWER_ON;
        case ESP_RST_BROWNOUT:
            return SystemResetReason::BROWNOUT;
        case ESP_RST_TASK_WDT:
            return SystemResetReason::TASK_WATCHDOG;
        case ESP_RST_INT_WDT:
            return SystemResetReason::INT_WATCHDOG;
        case ESP_RST_WDT:
            return SystemResetReason::OTHER_WATCHDOG;
        case ESP_RST_SW:
            return SystemResetReason::SOFTWARE;
        case ESP_RST_PANIC:
            return SystemResetReason::PANIC;
        case ESP_RST_DEEPSLEEP:
            return SystemResetReason::DEEP_SLEEP;
        case ESP_RST_EXT:
            return SystemResetReason::EXTERNAL_PIN;
        case ESP_RST_UNKNOWN:
        default:
            return SystemResetReason::UNKNOWN;
    }
}

uint32_t Esp32SystemHealthProvider::getFreeHeapBytes() const {
    return static_cast<uint32_t>(ESP.getFreeHeap());
}

uint32_t Esp32SystemHealthProvider::getMinFreeHeapBytes() const {
    return static_cast<uint32_t>(
        heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
}

uint32_t Esp32SystemHealthProvider::getTotalHeapBytes() const {
    return static_cast<uint32_t>(ESP.getHeapSize());
}

uint32_t Esp32SystemHealthProvider::getInternalFreeHeapBytes() const {
    return static_cast<uint32_t>(
        heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
}

uint32_t Esp32SystemHealthProvider::getLargestFreeBlockBytes() const {
    return static_cast<uint32_t>(
        heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
}

uint32_t Esp32SystemHealthProvider::getPsramSizeBytes() const {
    return static_cast<uint32_t>(ESP.getPsramSize());
}

uint32_t Esp32SystemHealthProvider::getFreePsramBytes() const {
    return static_cast<uint32_t>(ESP.getFreePsram());
}

uint32_t Esp32SystemHealthProvider::getFlashChipSizeBytes() const {
    return static_cast<uint32_t>(ESP.getFlashChipSize());
}

uint32_t Esp32SystemHealthProvider::getSketchSizeBytes() const {
    static portMUX_TYPE sMux = portMUX_INITIALIZER_UNLOCKED;
    static uint32_t sCachedSketchSize = 0UL;
    static bool sQueried = false;
    portENTER_CRITICAL(&sMux);
    const bool already = sQueried;
    const uint32_t cached = sCachedSketchSize;
    portEXIT_CRITICAL(&sMux);
    if (already) {
        return cached;
    }
    const uint32_t sz = static_cast<uint32_t>(ESP.getSketchSize());
    portENTER_CRITICAL(&sMux);
    if (!sQueried) {
        sCachedSketchSize = sz;
        sQueried          = true;
    }
    const uint32_t out = sCachedSketchSize;
    portEXIT_CRITICAL(&sMux);
    return out;
}

uint32_t Esp32SystemHealthProvider::getFreeSketchSpaceBytes() const {
    return static_cast<uint32_t>(ESP.getFreeSketchSpace());
}

uint32_t Esp32SystemHealthProvider::getCpuFreqMhz() const {
    return static_cast<uint32_t>(ESP.getCpuFreqMHz());
}

uint8_t Esp32SystemHealthProvider::getChipCores() const {
    return static_cast<uint8_t>(ESP.getChipCores());
}

uint8_t Esp32SystemHealthProvider::getChipRevision() const {
    return static_cast<uint8_t>(ESP.getChipRevision());
}

const char* Esp32SystemHealthProvider::getChipModel() const {
    const char* m = ESP.getChipModel();
    return (m != nullptr) ? m : "ESP32";
}

}  // namespace syshealth
}  // namespace tankview

#endif  // ARDUINO
