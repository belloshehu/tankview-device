#ifndef TANKVIEW_MOCK_SYSTEM_HEALTH_PROVIDER_H
#define TANKVIEW_MOCK_SYSTEM_HEALTH_PROVIDER_H

#include "ISystemHealthProvider.h"

namespace tankview {
namespace syshealth {

class MockSystemHealthProvider : public ISystemHealthProvider {
public:
    MockSystemHealthProvider()
        : resetReason_(SystemResetReason::POWER_ON),
          freeHeapBytes_(220000UL),
          minFreeHeapBytes_(200000UL),
          taskHealthOk_(true) {}

    SystemResetReason getResetReason() const override { return resetReason_; }
    uint32_t getFreeHeapBytes() const override { return freeHeapBytes_; }
    uint32_t getMinFreeHeapBytes() const override { return minFreeHeapBytes_; }
    bool isTaskHealthOk() const override { return taskHealthOk_; }

    void setResetReason(SystemResetReason r) { resetReason_ = r; }
    void setFreeHeapBytes(uint32_t bytes) {
        freeHeapBytes_ = bytes;
        if (bytes < minFreeHeapBytes_) {
            minFreeHeapBytes_ = bytes;
        }
    }
    void setMinFreeHeapBytes(uint32_t bytes) { minFreeHeapBytes_ = bytes; }
    void setTaskHealthOk(bool ok) { taskHealthOk_ = ok; }

private:
    SystemResetReason resetReason_;
    uint32_t          freeHeapBytes_;
    uint32_t          minFreeHeapBytes_;
    bool              taskHealthOk_;
};

}  // namespace syshealth
}  // namespace tankview

#endif  // TANKVIEW_MOCK_SYSTEM_HEALTH_PROVIDER_H
