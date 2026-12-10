#ifndef TANKVIEW_UPDATE_PROGRESS_MANAGER_H
#define TANKVIEW_UPDATE_PROGRESS_MANAGER_H

#include <stdint.h>

#include "FirmwareUpdateTypes.h"

namespace tankview {
namespace ota {

// Tracks bounded OTA transfer progress, cancellation window (only prior to commit),
// and throttled progress notifications for REST/WS/BLE/GLCD consumers.
class UpdateProgressManager {
public:
    using ProgressCallback = void (*)(void* ctx, const FirmwareUpdateProgress& progress);

    UpdateProgressManager();

    void setCallback(ProgressCallback cb, void* ctx) {
        cb_  = cb;
        ctx_ = ctx;
    }

    void reset();
    void setState(FirmwareUpdateState state, FirmwareUpdateError err = FirmwareUpdateError::ERR_NONE,
                  bool cancellable = false);
    void beginTransfer(uint32_t totalBytes);
    void advanceBytes(uint32_t deltaBytes);

    const FirmwareUpdateProgress& getProgress() const { return progress_; }

private:
    void notifyIfChanged(bool force);

    FirmwareUpdateProgress progress_;
    uint8_t                lastNotifiedPct_;
    FirmwareUpdateState    lastNotifiedState_;
    ProgressCallback       cb_;
    void*                  ctx_;
};

}  // namespace ota
}  // namespace tankview

#endif  // TANKVIEW_UPDATE_PROGRESS_MANAGER_H
