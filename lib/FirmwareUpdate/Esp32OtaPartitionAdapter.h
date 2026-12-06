#ifndef TANKVIEW_ESP32_OTA_PARTITION_ADAPTER_H
#define TANKVIEW_ESP32_OTA_PARTITION_ADAPTER_H

#include "UpdateTransportAdapter.h"

#ifdef ARDUINO
#include <esp_ota_ops.h>
#include <esp_partition.h>
#endif

namespace tankview {
namespace ota {

// Concrete ESP-IDF v4.4.7 dual-slot OTA partition adapter (app0 <-> app1).
// Uses native CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=1 for automatic pending-verify rollback.
class Esp32OtaPartitionAdapter : public IOtaPartitionAdapter {
public:
    Esp32OtaPartitionAdapter();

    OtaPartitionInfo queryPartitionInfo() const override;
    bool beginUpdate(uint32_t expectedImageBytes) override;
    bool writeChunk(const uint8_t* data, size_t len) override;
    bool endUpdate() override;
    void abortUpdate() override;
    bool commitBootPartition() override;
    bool markRunningAppValid() override;
    bool markRunningAppInvalidAndRollback() override;
    void requestReboot() override;

private:
#ifdef ARDUINO
    const esp_partition_t* updatePart_;
    esp_ota_handle_t       handle_;
    bool                   handleOpen_;
#endif
};

}  // namespace ota
}  // namespace tankview

#endif  // TANKVIEW_ESP32_OTA_PARTITION_ADAPTER_H
