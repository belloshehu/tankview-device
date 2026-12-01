#ifndef TANKVIEW_SYSTEM_HEALTH_MONITOR_H
#define TANKVIEW_SYSTEM_HEALTH_MONITOR_H

#include <stdint.h>

#include "HalInterfaces.h"
#include "ISystemHealthProvider.h"
#include "ResetReason.h"
#include "app_config.h"

namespace tankview {
namespace syshealth {

struct SystemHealthThresholds {
    uint32_t maxLoopBudgetUs;
    uint8_t  maxConsecutiveMissedDeadlines;
    uint32_t heapWarningBytes;
    uint32_t heapCriticalBytes;

    static SystemHealthThresholds createDefault() {
        return {app_config::SYSTEM_LOOP_BUDGET_US,
                app_config::SYSTEM_MAX_MISSED_DEADLINES,
                app_config::SYSTEM_HEAP_WARN_BYTES,
                app_config::SYSTEM_HEAP_CRIT_BYTES};
    }
};

// Prepared interface for Phase 6 persistent interrupted-session recovery.
struct InterruptedSessionNotice {
    bool              detected;
    uint32_t          interruptedSessionId;
    SystemResetReason resetReason;
    const char*       note;
};

struct SystemHealthSnapshot {
    SystemResetReason resetReason;
    bool              unexpectedResetDetected;
    bool              watchdogOrPanicReset;
    bool              watchdogEnabled;
    uint32_t          watchdogFeedCount;

    uint32_t          lastLoopDurationUs;
    uint32_t          maxLoopDurationUs;
    uint32_t          missedDeadlineCount;
    uint8_t           consecutiveMissedDeadlines;
    bool              loopDeadlineFault;

    uint32_t          freeHeapBytes;
    uint32_t          minFreeHeapBytes;
    bool              heapWarning;
    bool              heapCritical;
    bool              taskHealthOk;

    uint32_t          eventQueueOverflows;
    bool              configIntegrityOk;
    uint32_t          storageErrorCount;
    hal::TimeMs       uptimeMs;
    InterruptedSessionNotice interruptedSession;
};

class SystemHealthMonitor {
public:
    SystemHealthMonitor(const ISystemHealthProvider& provider, const hal::IClock& clock,
                        hal::IWatchdog* watchdog = nullptr);

    void init(const SystemHealthThresholds& thresholds = SystemHealthThresholds::createDefault());
    void beginLoop();
    void endLoop();
    void sampleSystemMetrics();

    // Feeds hardware watchdog ONLY if control loop & task health are not faulted.
    bool feedWatchdogIfHealthy();

    void reportEventQueueOverflow() { ++eventQueueOverflows_; }
    void reportStorageError() { ++storageErrorCount_; }
    void clearStorageErrors() { storageErrorCount_ = 0U; }
    void setConfigIntegrityOk(bool ok) { configIntegrityOk_ = ok; }
    void reportInterruptedSession(uint32_t sessionId, const char* note = "interrupted_by_reset");

    SystemHealthSnapshot getSnapshot() const;
    SystemResetReason getResetReason() const { return resetReason_; }
    bool wasUnexpectedReset() const { return unexpectedResetDetected_; }
    bool wasWatchdogOrPanicReset() const { return watchdogOrPanicReset_; }
    bool hasLoopDeadlineFault() const { return loopDeadlineFault_; }
    bool isHeapCritical() const { return heapCritical_; }

private:
    const ISystemHealthProvider& provider_;
    const hal::IClock&           clock_;
    hal::IWatchdog*              watchdog_;
    SystemHealthThresholds       thresholds_;

    SystemResetReason            resetReason_;
    bool                         unexpectedResetDetected_;
    bool                         watchdogOrPanicReset_;
    uint32_t                     watchdogFeedCount_;

    hal::TimeUs                  loopStartUs_;
    bool                         loopActive_;
    uint32_t                     lastLoopDurationUs_;
    uint32_t                     maxLoopDurationUs_;
    uint32_t                     missedDeadlineCount_;
    uint8_t                      consecutiveMissedDeadlines_;
    bool                         loopDeadlineFault_;

    uint32_t                     freeHeapBytes_;
    uint32_t                     minFreeHeapBytes_;
    bool                         heapWarning_;
    bool                         heapCritical_;
    bool                         taskHealthOk_;

    uint32_t                     eventQueueOverflows_;
    bool                         configIntegrityOk_;
    uint32_t                     storageErrorCount_;
    hal::TimeMs                  bootMs_;
    InterruptedSessionNotice     interruptedSession_;
};

}  // namespace syshealth
}  // namespace tankview

#endif  // TANKVIEW_SYSTEM_HEALTH_MONITOR_H
