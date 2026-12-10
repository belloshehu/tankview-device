#include "UpdateProgressManager.h"

namespace tankview {
namespace ota {

UpdateProgressManager::UpdateProgressManager()
    : progress_{},
      lastNotifiedPct_(0U),
      lastNotifiedState_(FirmwareUpdateState::IDLE),
      cb_(nullptr),
      ctx_(nullptr) {
    reset();
}

void UpdateProgressManager::reset() {
    progress_.state         = FirmwareUpdateState::IDLE;
    progress_.bytesReceived = 0UL;
    progress_.totalBytes    = 0UL;
    progress_.percent       = 0U;
    progress_.cancellable   = false;
    progress_.lastError     = FirmwareUpdateError::ERR_NONE;
    lastNotifiedPct_        = 0U;
    lastNotifiedState_      = FirmwareUpdateState::IDLE;
}

void UpdateProgressManager::setState(FirmwareUpdateState state, FirmwareUpdateError err,
                                     bool cancellable) {
    progress_.state       = state;
    progress_.lastError   = err;
    progress_.cancellable = cancellable;
    notifyIfChanged(true);
}

void UpdateProgressManager::beginTransfer(uint32_t totalBytes) {
    progress_.state         = FirmwareUpdateState::DOWNLOADING;
    progress_.bytesReceived = 0UL;
    progress_.totalBytes    = totalBytes;
    progress_.percent       = 0U;
    progress_.cancellable   = true;
    progress_.lastError     = FirmwareUpdateError::ERR_NONE;
    notifyIfChanged(true);
}

void UpdateProgressManager::advanceBytes(uint32_t deltaBytes) {
    progress_.bytesReceived += deltaBytes;
    if (progress_.totalBytes > 0UL) {
        const uint64_t pct = (static_cast<uint64_t>(progress_.bytesReceived) * 100ULL) /
                             static_cast<uint64_t>(progress_.totalBytes);
        progress_.percent = (pct > 100ULL) ? 100U : static_cast<uint8_t>(pct);
    }
    notifyIfChanged(false);
}

void UpdateProgressManager::notifyIfChanged(bool force) {
    if (cb_ == nullptr) {
        return;
    }
    if (force || progress_.state != lastNotifiedState_ ||
        progress_.percent >= static_cast<uint8_t>(lastNotifiedPct_ + 5U) ||
        progress_.percent == 100U) {
        lastNotifiedState_ = progress_.state;
        lastNotifiedPct_   = progress_.percent;
        cb_(ctx_, progress_);
    }
}

}  // namespace ota
}  // namespace tankview
