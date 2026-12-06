#ifndef TANKVIEW_MOCK_OTA_PARTITION_ADAPTER_H
#define TANKVIEW_MOCK_OTA_PARTITION_ADAPTER_H

#include <string.h>

#include "UpdateTransportAdapter.h"
#include "app_config.h"

namespace tankview {
namespace ota {

// Deterministic host-test OTA partition adapter simulating dual app0/app1 slots,
// rollback pending-verify state, flash write errors, and power interruption cleanly.
class MockOtaPartitionAdapter : public IOtaPartitionAdapter {
public:
    MockOtaPartitionAdapter()
        : dualSlot_(true),
          rollbackSupported_(true),
          pendingVerify_(false),
          slotCapacity_(app_config::OTA_APP_SLOT_CAPACITY_BYTES),
          activeWrite_(false),
          failWriteAtByte_(0UL),
          bytesWritten_(0UL),
          committed_(false),
          markedValid_(false),
          rolledBack_(false),
          rebootRequested_(false),
          aborted_(false) {
        strncpy(runningLabel_, "app0", sizeof(runningLabel_) - 1U);
        strncpy(nextLabel_, "app1", sizeof(nextLabel_) - 1U);
    }

    void setPendingVerify(bool pending) { pendingVerify_ = pending; }
    void setSlotCapacity(uint32_t cap) { slotCapacity_ = cap; }
    void setFailWriteAtByte(uint32_t byteOffset) { failWriteAtByte_ = byteOffset; }
    void setRollbackSupported(bool supported) { rollbackSupported_ = supported; }

    OtaPartitionInfo queryPartitionInfo() const override {
        OtaPartitionInfo info{};
        info.dualSlotSupported   = dualSlot_;
        info.rollbackSupported   = rollbackSupported_;
        info.pendingVerify       = pendingVerify_;
        info.nextUpdateSizeBytes = slotCapacity_;
        strncpy(info.runningLabel, runningLabel_, sizeof(info.runningLabel) - 1U);
        strncpy(info.nextUpdateLabel, nextLabel_, sizeof(info.nextUpdateLabel) - 1U);
        return info;
    }

    bool beginUpdate(uint32_t expectedImageBytes) override {
        if (!dualSlot_ || expectedImageBytes == 0UL || expectedImageBytes > slotCapacity_) {
            return false;
        }
        activeWrite_  = true;
        bytesWritten_ = 0UL;
        committed_    = false;
        aborted_      = false;
        return true;
    }

    bool writeChunk(const uint8_t* data, size_t len) override {
        if (!activeWrite_ || data == nullptr || len == 0U) {
            return false;
        }
        if (failWriteAtByte_ > 0UL && bytesWritten_ + len >= failWriteAtByte_) {
            return false;
        }
        if (bytesWritten_ + len > slotCapacity_) {
            return false;
        }
        bytesWritten_ += static_cast<uint32_t>(len);
        return true;
    }

    bool endUpdate() override {
        if (!activeWrite_) {
            return false;
        }
        activeWrite_ = false;
        return bytesWritten_ > 0UL;
    }

    void abortUpdate() override {
        activeWrite_  = false;
        bytesWritten_ = 0UL;
        aborted_      = true;
    }

    bool commitBootPartition() override {
        if (activeWrite_ || bytesWritten_ == 0UL) {
            return false;
        }
        committed_ = true;
        return true;
    }

    bool markRunningAppValid() override {
        pendingVerify_ = false;
        markedValid_   = true;
        return true;
    }

    bool markRunningAppInvalidAndRollback() override {
        if (!rollbackSupported_) {
            return false;
        }
        pendingVerify_ = false;
        rolledBack_    = true;
        return true;
    }

    void requestReboot() override { rebootRequested_ = true; }

    uint32_t getBytesWritten() const { return bytesWritten_; }
    bool wasCommitted() const { return committed_; }
    bool wasMarkedValid() const { return markedValid_; }
    bool wasRolledBack() const { return rolledBack_; }
    bool wasRebootRequested() const { return rebootRequested_; }
    bool wasAborted() const { return aborted_; }

private:
    bool     dualSlot_;
    bool     rollbackSupported_;
    bool     pendingVerify_;
    uint32_t slotCapacity_;
    char     runningLabel_[12];
    char     nextLabel_[12];
    bool     activeWrite_;
    uint32_t failWriteAtByte_;
    uint32_t bytesWritten_;
    bool     committed_;
    bool     markedValid_;
    bool     rolledBack_;
    bool     rebootRequested_;
    bool     aborted_;
};

}  // namespace ota
}  // namespace tankview

#endif  // TANKVIEW_MOCK_OTA_PARTITION_ADAPTER_H
