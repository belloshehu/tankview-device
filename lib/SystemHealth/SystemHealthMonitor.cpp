#include "SystemHealthMonitor.h"

namespace tankview {
namespace syshealth {

SystemHealthMonitor::SystemHealthMonitor(const ISystemHealthProvider& provider,
                                         const hal::IClock& clock, hal::IWatchdog* watchdog)
    : provider_(provider),
      clock_(clock),
      watchdog_(watchdog),
      thresholds_(SystemHealthThresholds::createDefault()),
      resetReason_(SystemResetReason::UNKNOWN),
      unexpectedResetDetected_(false),
      watchdogOrPanicReset_(false),
      watchdogFeedCount_(0U),
      loopStartUs_(0U),
      loopActive_(false),
      lastLoopDurationUs_(0U),
      maxLoopDurationUs_(0U),
      missedDeadlineCount_(0U),
      consecutiveMissedDeadlines_(0U),
      loopDeadlineFault_(false),
      freeHeapBytes_(0U),
      minFreeHeapBytes_(0U),
      heapWarning_(false),
      heapCritical_(false),
      taskHealthOk_(true),
      eventQueueOverflows_(0U),
      configIntegrityOk_(true),
      storageErrorCount_(0U),
      bootMs_(0U),
      interruptedSession_{false, 0U, SystemResetReason::UNKNOWN, "none"} {}

void SystemHealthMonitor::init(const SystemHealthThresholds& thresholds) {
    thresholds_                 = thresholds;
    bootMs_                     = clock_.millis();
    resetReason_                = provider_.getResetReason();
    unexpectedResetDetected_    = isUnexpectedReset(resetReason_);
    watchdogOrPanicReset_       = isWatchdogOrPanicReset(resetReason_);
    lastLoopDurationUs_         = 0U;
    maxLoopDurationUs_          = 0U;
    missedDeadlineCount_        = 0U;
    consecutiveMissedDeadlines_ = 0U;
    loopDeadlineFault_          = false;
    eventQueueOverflows_        = 0U;
    storageErrorCount_          = 0U;
    configIntegrityOk_          = true;
    interruptedSession_         = {false, 0U, resetReason_, "none"};
    sampleSystemMetrics();
}

void SystemHealthMonitor::beginLoop() {
    loopStartUs_ = clock_.micros();
    loopActive_  = true;
}

void SystemHealthMonitor::endLoop() {
    if (!loopActive_) {
        return;
    }
    loopActive_               = false;
    const hal::TimeUs elapsed = clock_.micros() - loopStartUs_;
    lastLoopDurationUs_       = elapsed;
    if (elapsed > maxLoopDurationUs_) {
        maxLoopDurationUs_ = elapsed;
    }

    if (thresholds_.maxLoopBudgetUs > 0UL && elapsed > thresholds_.maxLoopBudgetUs) {
        ++missedDeadlineCount_;
        if (consecutiveMissedDeadlines_ < 255U) {
            ++consecutiveMissedDeadlines_;
        }
        if (consecutiveMissedDeadlines_ >= thresholds_.maxConsecutiveMissedDeadlines) {
            loopDeadlineFault_ = true;
        }
    } else {
        consecutiveMissedDeadlines_ = 0U;
    }
    sampleSystemMetrics();
}

void SystemHealthMonitor::sampleSystemMetrics() {
    freeHeapBytes_    = provider_.getFreeHeapBytes();
    minFreeHeapBytes_ = provider_.getMinFreeHeapBytes();
    taskHealthOk_     = provider_.isTaskHealthOk();
    heapWarning_      = (freeHeapBytes_ <= thresholds_.heapWarningBytes);
    heapCritical_     = (freeHeapBytes_ <= thresholds_.heapCriticalBytes);
}

bool SystemHealthMonitor::feedWatchdogIfHealthy() {
    if (watchdog_ == nullptr || !watchdog_->isEnabled()) {
        return false;
    }
    if (loopDeadlineFault_ || !taskHealthOk_) {
        return false;
    }
    watchdog_->feed();
    ++watchdogFeedCount_;
    return true;
}

void SystemHealthMonitor::reportInterruptedSession(uint32_t sessionId, const char* note) {
    interruptedSession_.detected             = true;
    interruptedSession_.interruptedSessionId = sessionId;
    interruptedSession_.resetReason          = resetReason_;
    interruptedSession_.note                 = (note != nullptr) ? note : "interrupted_by_reset";
}

SystemHealthSnapshot SystemHealthMonitor::getSnapshot() const {
    SystemHealthSnapshot snap{};
    snap.resetReason                = resetReason_;
    snap.unexpectedResetDetected    = unexpectedResetDetected_;
    snap.watchdogOrPanicReset       = watchdogOrPanicReset_;
    snap.watchdogEnabled            = (watchdog_ != nullptr && watchdog_->isEnabled());
    snap.watchdogFeedCount          = watchdogFeedCount_;
    snap.lastLoopDurationUs         = lastLoopDurationUs_;
    snap.maxLoopDurationUs          = maxLoopDurationUs_;
    snap.missedDeadlineCount        = missedDeadlineCount_;
    snap.consecutiveMissedDeadlines = consecutiveMissedDeadlines_;
    snap.loopDeadlineFault          = loopDeadlineFault_;
    snap.freeHeapBytes              = freeHeapBytes_;
    snap.minFreeHeapBytes           = minFreeHeapBytes_;
    snap.heapWarning                = heapWarning_;
    snap.heapCritical               = heapCritical_;
    snap.taskHealthOk               = taskHealthOk_;
    snap.eventQueueOverflows        = eventQueueOverflows_;
    snap.configIntegrityOk          = configIntegrityOk_;
    snap.storageErrorCount          = storageErrorCount_;
    snap.uptimeMs                   = clock_.millis() - bootMs_;
    snap.interruptedSession         = interruptedSession_;
    return snap;
}

}  // namespace syshealth
}  // namespace tankview
