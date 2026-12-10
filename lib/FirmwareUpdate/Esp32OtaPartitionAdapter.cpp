#include "Esp32OtaPartitionAdapter.h"

#include <string.h>

#ifdef ARDUINO
#include <esp_system.h>
#endif

namespace tankview {
namespace ota {

Esp32OtaPartitionAdapter::Esp32OtaPartitionAdapter()
#ifdef ARDUINO
    : updatePart_(nullptr), handle_(0U), handleOpen_(false)
#endif
{}

OtaPartitionInfo Esp32OtaPartitionAdapter::queryPartitionInfo() const {
    OtaPartitionInfo info{};
#ifdef ARDUINO
    const esp_partition_t* running = esp_ota_get_running_partition();
    const esp_partition_t* next    = esp_ota_get_next_update_partition(nullptr);
    if (running != nullptr) {
        strncpy(info.runningLabel, running->label, sizeof(info.runningLabel) - 1U);
        esp_ota_img_states_t st = ESP_OTA_IMG_UNDEFINED;
        if (esp_ota_get_state_partition(running, &st) == ESP_OK) {
            info.pendingVerify = (st == ESP_OTA_IMG_PENDING_VERIFY);
        }
    }
    if (next != nullptr) {
        strncpy(info.nextUpdateLabel, next->label, sizeof(info.nextUpdateLabel) - 1U);
        info.nextUpdateSizeBytes = next->size;
        info.dualSlotSupported   = (running != nullptr && next != running);
    }
#ifdef CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
    info.rollbackSupported = info.dualSlotSupported;
#else
    info.rollbackSupported = false;
#endif
#else
    strncpy(info.runningLabel, "host", sizeof(info.runningLabel) - 1U);
    strncpy(info.nextUpdateLabel, "none", sizeof(info.nextUpdateLabel) - 1U);
#endif
    return info;
}

bool Esp32OtaPartitionAdapter::beginUpdate(uint32_t expectedImageBytes) {
#ifdef ARDUINO
    if (handleOpen_) {
        abortUpdate();
    }
    updatePart_ = esp_ota_get_next_update_partition(nullptr);
    if (updatePart_ == nullptr || expectedImageBytes == 0UL ||
        expectedImageBytes > updatePart_->size) {
        updatePart_ = nullptr;
        return false;
    }
    // Use OTA_WITH_SEQUENTIAL_WRITES so flash erase happens progressively per sector rather than
    // stalling both cores with a single multi-second full-partition erase!
    const esp_err_t rc = esp_ota_begin(updatePart_, OTA_WITH_SEQUENTIAL_WRITES, &handle_);
    if (rc != ESP_OK) {
        updatePart_ = nullptr;
        handle_     = 0U;
        return false;
    }
    handleOpen_ = true;
    return true;
#else
    (void)expectedImageBytes;
    return false;
#endif
}

bool Esp32OtaPartitionAdapter::writeChunk(const uint8_t* data, size_t len) {
#ifdef ARDUINO
    if (!handleOpen_ || data == nullptr || len == 0U) {
        return false;
    }
    return esp_ota_write(handle_, data, len) == ESP_OK;
#else
    (void)data;
    (void)len;
    return false;
#endif
}

bool Esp32OtaPartitionAdapter::endUpdate() {
#ifdef ARDUINO
    if (!handleOpen_) {
        return false;
    }
    handleOpen_ = false;
    const esp_err_t rc = esp_ota_end(handle_);
    handle_            = 0U;
    return rc == ESP_OK;
#else
    return false;
#endif
}

void Esp32OtaPartitionAdapter::abortUpdate() {
#ifdef ARDUINO
    if (handleOpen_) {
        (void)esp_ota_abort(handle_);
        handleOpen_ = false;
        handle_     = 0U;
    }
    updatePart_ = nullptr;
#endif
}

bool Esp32OtaPartitionAdapter::commitBootPartition() {
#ifdef ARDUINO
    if (handleOpen_ || updatePart_ == nullptr) {
        return false;
    }
    return esp_ota_set_boot_partition(updatePart_) == ESP_OK;
#else
    return false;
#endif
}

bool Esp32OtaPartitionAdapter::markRunningAppValid() {
#ifdef ARDUINO
    return esp_ota_mark_app_valid_cancel_rollback() == ESP_OK;
#else
    return false;
#endif
}

bool Esp32OtaPartitionAdapter::markRunningAppInvalidAndRollback() {
#ifdef ARDUINO
    return esp_ota_mark_app_invalid_rollback_and_reboot() == ESP_OK;
#else
    return false;
#endif
}

void Esp32OtaPartitionAdapter::requestReboot() {
#ifdef ARDUINO
    esp_restart();
#endif
}

}  // namespace ota
}  // namespace tankview
