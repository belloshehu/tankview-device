#ifndef TANKVIEW_NTP_SYNC_MANAGER_H
#define TANKVIEW_NTP_SYNC_MANAGER_H

#include <stdint.h>

#include "HalInterfaces.h"
#include "TimeService.h"
#include "app_config.h"

namespace tankview {
namespace timesvc {

using TimeSyncedCallbackFn = void (*)(void* userCtx, uint64_t epochSec);

class INtpProvider {
public:
    virtual ~INtpProvider() = default;
    virtual bool startAsyncSync(const char* primaryServer, const char* secondaryServer) = 0;
    virtual bool pollSyncedEpoch(uint64_t& outEpochSec) = 0;
    virtual void stop() = 0;
};

#ifdef ARDUINO
class Esp32NtpProvider : public INtpProvider {
public:
    bool startAsyncSync(const char* primaryServer, const char* secondaryServer) override;
    bool pollSyncedEpoch(uint64_t& outEpochSec) override;
    void stop() override;
};
#endif

class MockNtpProvider : public INtpProvider {
public:
    MockNtpProvider() : started_(false), hasEpoch_(false), mockEpochSec_(0ULL), startCalls_(0U) {}

    bool startAsyncSync(const char* /*primaryServer*/, const char* /*secondaryServer*/) override {
        started_ = true;
        ++startCalls_;
        return true;
    }
    bool pollSyncedEpoch(uint64_t& outEpochSec) override {
        if (!started_ || !hasEpoch_) {
            return false;
        }
        outEpochSec = mockEpochSec_;
        return true;
    }
    void stop() override { started_ = false; }

    void setSimulatedResponse(bool available, uint64_t epochSec) {
        hasEpoch_     = available;
        mockEpochSec_ = epochSec;
    }
    uint32_t getStartCalls() const { return startCalls_; }

private:
    bool     started_;
    bool     hasEpoch_;
    uint64_t mockEpochSec_;
    uint32_t startCalls_;
};

// Asynchronous NTP Time Synchronization Manager (Phase 8 Section 17 & 18).
// - Runs on Core 0 NetworkTask when STA has local IP.
// - Updates TimeService (UTC internally) and notifies PredictionEngine cleanly without
//   ever modifying monotonic safety/pump timers.
class NtpSyncManager {
public:
    NtpSyncManager(INtpProvider& provider, TimeService& timeService, const hal::IClock& clock);

    void configure(bool enabled, const char* primaryServer, const char* secondaryServer,
                   int16_t tzOffsetMin);
    void setOnSyncedCallback(TimeSyncedCallbackFn fn, void* userCtx) {
        onSyncedFn_  = fn;
        onSyncedCtx_ = userCtx;
    }

    void requestImmediateSync();
    void tick(bool networkHasIp);

    bool isSyncInProgress() const { return syncInProgress_; }
    uint32_t getSuccessCount() const { return successCount_; }
    uint32_t getFailureCount() const { return failureCount_; }

private:
    INtpProvider&        provider_;
    TimeService&         timeService_;
    const hal::IClock&   clock_;

    bool                 enabled_;
    char                 primaryServer_[48];
    char                 secondaryServer_[48];
    bool                 syncInProgress_;
    bool                 immediateRequested_;
    hal::TimeMs          syncStartedMs_;
    hal::TimeMs          lastAttemptMs_;
    hal::TimeMs          lastSuccessMs_;
    uint32_t             successCount_;
    uint32_t             failureCount_;

    TimeSyncedCallbackFn onSyncedFn_;
    void*                onSyncedCtx_;
};

}  // namespace timesvc
}  // namespace tankview

#endif  // TANKVIEW_NTP_SYNC_MANAGER_H
