#include "FaultManager.h"

#include <string.h>

namespace tankview {
namespace fault {

FaultManager::FaultManager()
    : policy_(),
      autoRetry_{false, 2U, 120UL},
      autoRetryCount_(0U),
      lastAutoRetryMs_(0U),
      activeCount_(0U),
      historyHead_(0U),
      historyCount_(0U),
      nextFaultId_(1U),
      eventLog_() {
    memset(active_, 0, sizeof(active_));
    memset(history_, 0, sizeof(history_));
    memset(trackers_, 0, sizeof(trackers_));
}

void FaultManager::resetAll() {
    activeCount_    = 0U;
    historyHead_    = 0U;
    historyCount_   = 0U;
    autoRetryCount_ = 0U;
    lastAutoRetryMs_ = 0U;
    memset(active_, 0, sizeof(active_));
    memset(history_, 0, sizeof(history_));
    memset(trackers_, 0, sizeof(trackers_));
    eventLog_.clear();
}

SafetyEventRecord FaultManager::makeEvent(SafetyEventType type, FaultCode code, FaultSeverity sev,
                                          FaultConfidence conf, hal::TimeMs nowMs,
                                          const FaultContextSnapshot& ctx,
                                          const char* detail) const {
    SafetyEventRecord e{};
    e.type             = type;
    e.faultCode        = code;
    e.severity         = sev;
    e.confidence       = conf;
    e.timestampMs      = nowMs;
    e.configRevision   = ctx.configRevision;
    e.sessionId        = ctx.sessionId;
    e.simulated        = ctx.simulated;
    e.activeSensorType = ctx.activeSensorType;
    e.sensorHealth     = ctx.sensorHealth;
    e.sensorLevelValid = ctx.sensorLevelValid;
    e.sensorLevelPct   = ctx.sensorLevelPct;
    e.pumpState        = ctx.pumpState;
    e.pumpRuntimeSec   = ctx.pumpRuntimeSec;
    e.detail           = (detail != nullptr) ? detail : getFaultMetadata(code).shortName;
    return e;
}

void FaultManager::logSafetyEvent(SafetyEventType type, FaultCode code, FaultSeverity sev,
                                  FaultConfidence conf, hal::TimeMs nowMs,
                                  const FaultContextSnapshot& ctx, const char* detail,
                                  bool bypassRateLimit) {
    eventLog_.push(makeEvent(type, code, sev, conf, nowMs, ctx, detail), bypassRateLimit);
}

FaultRecord* FaultManager::findActiveMutable(FaultCode code) {
    for (size_t i = 0U; i < activeCount_; ++i) {
        if (active_[i].code == code) {
            return &active_[i];
        }
    }
    return nullptr;
}

FaultManager::ConditionTracker* FaultManager::findOrCreateTracker(FaultCode code) {
    ConditionTracker* freeSlot = nullptr;
    for (size_t i = 0U; i < app_config::FAULT_MAX_ACTIVE; ++i) {
        if (trackers_[i].inUse && trackers_[i].code == code) {
            return &trackers_[i];
        }
        if (!trackers_[i].inUse && freeSlot == nullptr) {
            freeSlot = &trackers_[i];
        }
    }
    if (freeSlot != nullptr) {
        freeSlot->code        = code;
        freeSlot->failStreak  = 0U;
        freeSlot->clearStreak = 0U;
        freeSlot->inUse       = true;
    }
    return freeSlot;
}

uint32_t FaultManager::raiseFault(FaultCode code, FaultSeverity severity,
                                  FaultConfidence confidence, FaultSource source, hal::TimeMs nowMs,
                                  const FaultContextSnapshot& ctx, float evidenceVal,
                                  float evidenceAux, const char* evidenceText) {
    if (code == FaultCode::NONE) {
        return 0U;
    }

    const FaultCodeMetadata& meta = getFaultMetadata(code);
    const FaultResponseMask resp  = policy_.getResponse(code);
    const bool shouldLatch        = ((resp & (RESP_ENTER_LOCKOUT | RESP_REQUIRE_ACK |
                                              RESP_REQUIRE_SERVICE)) != 0U);

    FaultRecord* existing = findActiveMutable(code);
    if (existing != nullptr) {
        const FaultSeverity prevSev    = existing->severity;
        const FaultConfidence prevConf = existing->confidence;

        existing->lastOccurrenceMs = nowMs;
        ++existing->occurrenceCount;
        existing->recoveryEligible = false;  // Condition is active again
        existing->evidenceValue    = evidenceVal;
        existing->evidenceAux      = evidenceAux;
        if (evidenceText != nullptr) {
            existing->evidenceText = evidenceText;
        }
        existing->configRevision   = ctx.configRevision;
        existing->relatedSessionId = ctx.sessionId;
        existing->simulatedFault   = existing->simulatedFault || ctx.simulated;

        if (static_cast<uint8_t>(severity) > static_cast<uint8_t>(prevSev)) {
            existing->severity = severity;
            logSafetyEvent(SafetyEventType::FAULT_SEVERITY_CHANGED, code, severity,
                           existing->confidence, nowMs, ctx, meta.shortName, true);
        }
        if (static_cast<uint8_t>(confidence) > static_cast<uint8_t>(prevConf)) {
            existing->confidence = confidence;
            if (confidence == FaultConfidence::CONFIRMED) {
                logSafetyEvent(SafetyEventType::FAULT_CONFIRMED, code, existing->severity,
                               confidence, nowMs, ctx, meta.shortName, true);
            }
        }
        if (shouldLatch) {
            existing->latched = true;
        }
        return existing->faultId;
    }

    // Allocate slot in bounded active table (evict lowest-severity INFO/WARNING if full).
    size_t targetIdx = activeCount_;
    if (activeCount_ >= app_config::FAULT_MAX_ACTIVE) {
        size_t evictIdx = app_config::FAULT_MAX_ACTIVE;
        uint8_t lowest  = 255U;
        for (size_t i = 0U; i < activeCount_; ++i) {
            const uint8_t sevRank = static_cast<uint8_t>(active_[i].severity);
            if (!active_[i].latched && sevRank < lowest) {
                lowest   = sevRank;
                evictIdx = i;
            }
        }
        if (evictIdx >= app_config::FAULT_MAX_ACTIVE ||
            lowest >= static_cast<uint8_t>(severity)) {
            return 0U;  // Do not evict higher/equal latched faults
        }
        archiveAndRemoveActive(evictIdx, nowMs, ctx);
        targetIdx = activeCount_;
    }

    FaultRecord& rec       = active_[targetIdx];
    rec                    = FaultRecord{};
    rec.faultId            = nextFaultId_++;
    rec.code               = code;
    rec.category           = meta.category;
    rec.severity           = severity;
    rec.confidence         = confidence;
    rec.source             = source;
    rec.description        = meta.description;
    rec.firstOccurrenceMs  = nowMs;
    rec.lastOccurrenceMs   = nowMs;
    rec.occurrenceCount    = 1U;
    rec.active             = true;
    rec.acknowledged       = false;
    rec.latched            = shouldLatch;
    rec.recoveryEligible   = false;
    rec.evidenceValue      = evidenceVal;
    rec.evidenceAux        = evidenceAux;
    rec.evidenceText       = (evidenceText != nullptr) ? evidenceText : meta.shortName;
    rec.recommendedAction  = meta.correctiveAction;
    rec.configRevision     = ctx.configRevision;
    rec.relatedSessionId   = ctx.sessionId;
    rec.simulatedFault     = ctx.simulated;
    const uint32_t newId   = rec.faultId;
    ++activeCount_;

    // Keep active fault list ordered highest-severity-first (CRITICAL -> ERROR -> WARN -> INFO)
    // so GLCD Active Faults always surfaces the most severe fault at index 0.
    for (size_t i = activeCount_ - 1U; i > 0U; --i) {
        const FaultRecord& cur  = active_[i];
        const FaultRecord& prev = active_[i - 1U];
        const bool higher =
            (static_cast<uint8_t>(cur.severity) > static_cast<uint8_t>(prev.severity)) ||
            (cur.severity == prev.severity && cur.latched && !prev.latched);
        if (!higher) {
            break;
        }
        const FaultRecord tmp = active_[i - 1U];
        active_[i - 1U]       = active_[i];
        active_[i]            = tmp;
    }

    logSafetyEvent(SafetyEventType::FAULT_DETECTED, code, severity, confidence, nowMs, ctx,
                   meta.shortName, severity == FaultSeverity::CRITICAL);
    if (confidence == FaultConfidence::CONFIRMED) {
        logSafetyEvent(SafetyEventType::FAULT_CONFIRMED, code, severity, confidence, nowMs, ctx,
                       meta.shortName, false);
    }
    return newId;
}

void FaultManager::observeCondition(FaultCode code, bool conditionPresent, FaultSeverity severity,
                                    FaultConfidence confidence, FaultSource source,
                                    hal::TimeMs nowMs, const FaultContextSnapshot& ctx,
                                    uint8_t confirmCount, uint8_t recoveryCount, float evidenceVal,
                                    const char* evidenceText) {
    const uint8_t reqConfirm  = (confirmCount == 0U) ? 1U : confirmCount;
    const uint8_t reqRecovery = (recoveryCount == 0U) ? 1U : recoveryCount;

    ConditionTracker* tr = findOrCreateTracker(code);

    // Critical shutdown conditions MUST NOT be delayed by confirmation counters (Section 8).
    const bool immediate = (severity == FaultSeverity::CRITICAL);

    if (conditionPresent) {
        if (tr != nullptr) {
            tr->clearStreak = 0U;
            if (tr->failStreak < 255U) {
                ++tr->failStreak;
            }
        }
        if (immediate || tr == nullptr || tr->failStreak >= reqConfirm) {
            raiseFault(code, severity, confidence, source, nowMs, ctx, evidenceVal, 0.0f,
                       evidenceText);
        }
    } else {
        if (tr != nullptr) {
            tr->failStreak = 0U;
            if (tr->clearStreak < 255U) {
                ++tr->clearStreak;
            }
            if (tr->clearStreak >= reqRecovery) {
                markConditionCleared(code, nowMs, ctx);
                tr->inUse = false;
            }
        } else {
            markConditionCleared(code, nowMs, ctx);
        }
    }
}

void FaultManager::markConditionCleared(FaultCode code, hal::TimeMs nowMs,
                                        const FaultContextSnapshot& ctx) {
    for (size_t i = 0U; i < activeCount_; ++i) {
        if (active_[i].code == code) {
            active_[i].recoveryEligible = true;
            const FaultResponseMask resp = policy_.getResponse(code);
            const bool requiresManual =
                active_[i].latched ||
                ((resp & (RESP_ENTER_LOCKOUT | RESP_REQUIRE_ACK | RESP_REQUIRE_SERVICE)) != 0U);
            if (!requiresManual) {
                archiveAndRemoveActive(i, nowMs, ctx);
            }
            return;
        }
    }
}

bool FaultManager::acknowledgeFault(uint32_t faultId, hal::TimeMs nowMs,
                                    const FaultContextSnapshot& ctx) {
    for (size_t i = 0U; i < activeCount_; ++i) {
        if (active_[i].faultId == faultId) {
            if (!active_[i].acknowledged) {
                active_[i].acknowledged = true;
                logSafetyEvent(SafetyEventType::FAULT_ACKNOWLEDGED, active_[i].code,
                               active_[i].severity, active_[i].confidence, nowMs, ctx,
                               "user_ack", true);
            }
            // Note: Acknowledging NEVER clears an active unsafe condition!
            return true;
        }
    }
    return false;
}

size_t FaultManager::acknowledgeAllActive(hal::TimeMs nowMs, const FaultContextSnapshot& ctx) {
    size_t acked = 0U;
    for (size_t i = 0U; i < activeCount_; ++i) {
        if (!active_[i].acknowledged) {
            active_[i].acknowledged = true;
            ++acked;
            logSafetyEvent(SafetyEventType::FAULT_ACKNOWLEDGED, active_[i].code,
                           active_[i].severity, active_[i].confidence, nowMs, ctx,
                           "user_ack_all", true);
        }
    }
    return acked;
}

size_t FaultManager::clearEligibleFaults(bool authorized, hal::TimeMs nowMs,
                                         const FaultContextSnapshot& ctx) {
    size_t cleared = 0U;
    size_t i       = 0U;
    while (i < activeCount_) {
        const FaultRecord& r         = active_[i];
        const FaultResponseMask resp = policy_.getResponse(r.code);
        const bool needsAuth         = (r.severity == FaultSeverity::CRITICAL) ||
                                       ((resp & (RESP_ENTER_LOCKOUT | RESP_REQUIRE_SERVICE)) != 0U);
        const bool needsAck          = ((resp & RESP_REQUIRE_ACK) != 0U);

        // Active unrecovered conditions CANNOT be cleared by reset.
        if (!r.recoveryEligible) {
            ++i;
            continue;
        }
        if (needsAuth && !authorized) {
            ++i;
            continue;
        }
        if (needsAck && !r.acknowledged && !authorized) {
            ++i;
            continue;
        }

        archiveAndRemoveActive(i, nowMs, ctx);
        ++cleared;
    }
    if (cleared > 0U && activeCount_ == 0U) {
        autoRetryCount_ = 0U;
    }
    return cleared;
}

bool FaultManager::tryAutoRetry(hal::TimeMs nowMs, const FaultContextSnapshot& ctx) {
    // Auto-retry is disabled by default and NEVER retries CRITICAL faults (Section 18).
    if (!autoRetry_.enabled || hasActiveLockoutFault()) {
        return false;
    }
    if (getHighestActiveSeverity() == FaultSeverity::CRITICAL) {
        return false;
    }
    if (activeCount_ == 0U) {
        return false;
    }
    if ((nowMs - lastAutoRetryMs_) < (autoRetry_.retryCooldownSec * 1000UL)) {
        return false;
    }
    if (autoRetryCount_ >= autoRetry_.maxRetries) {
        // Escalate repeated transient failures into latched lockout
        for (size_t i = 0U; i < activeCount_; ++i) {
            active_[i].latched  = true;
            active_[i].severity = FaultSeverity::CRITICAL;
        }
        logSafetyEvent(SafetyEventType::LOCKOUT_ENTERED, active_[0].code, FaultSeverity::CRITICAL,
                       active_[0].confidence, nowMs, ctx, "retry_exhausted", true);
        return false;
    }

    const size_t cleared = clearEligibleFaults(false, nowMs, ctx);
    if (cleared > 0U) {
        ++autoRetryCount_;
        lastAutoRetryMs_ = nowMs;
        return true;
    }
    return false;
}

void FaultManager::archiveAndRemoveActive(size_t idx, hal::TimeMs nowMs,
                                          const FaultContextSnapshot& ctx) {
    if (idx >= activeCount_) {
        return;
    }
    FaultRecord archived = active_[idx];
    archived.active      = false;

    history_[historyHead_] = archived;
    historyHead_           = (historyHead_ + 1U) % app_config::FAULT_HISTORY_SIZE;
    if (historyCount_ < app_config::FAULT_HISTORY_SIZE) {
        ++historyCount_;
    }

    logSafetyEvent(SafetyEventType::FAULT_CLEARED, archived.code, archived.severity,
                   archived.confidence, nowMs, ctx, "cleared", true);

    for (size_t i = idx + 1U; i < activeCount_; ++i) {
        active_[i - 1U] = active_[i];
    }
    --activeCount_;
}

const FaultRecord* FaultManager::getActiveFault(size_t index) const {
    return (index < activeCount_) ? &active_[index] : nullptr;
}

const FaultRecord* FaultManager::findActiveByCode(FaultCode code) const {
    for (size_t i = 0U; i < activeCount_; ++i) {
        if (active_[i].code == code) {
            return &active_[i];
        }
    }
    return nullptr;
}

const FaultRecord* FaultManager::findActiveById(uint32_t faultId) const {
    for (size_t i = 0U; i < activeCount_; ++i) {
        if (active_[i].faultId == faultId) {
            return &active_[i];
        }
    }
    return nullptr;
}

const FaultRecord* FaultManager::getHighestPriorityActiveFault() const {
    if (activeCount_ == 0U) {
        return nullptr;
    }
    const FaultRecord* best = &active_[0];
    for (size_t i = 1U; i < activeCount_; ++i) {
        const FaultRecord& c = active_[i];
        if (static_cast<uint8_t>(c.severity) > static_cast<uint8_t>(best->severity)) {
            best = &c;
        } else if (c.severity == best->severity && c.latched && !best->latched) {
            best = &c;
        }
    }
    return best;
}

bool FaultManager::hasActiveLockoutFault() const {
    for (size_t i = 0U; i < activeCount_; ++i) {
        const FaultResponseMask resp = policy_.getResponse(active_[i].code);
        if ((resp & RESP_ENTER_LOCKOUT) != 0U ||
            (active_[i].severity == FaultSeverity::CRITICAL && active_[i].latched)) {
            return true;
        }
    }
    return false;
}

bool FaultManager::hasActiveStopPumpFault() const {
    for (size_t i = 0U; i < activeCount_; ++i) {
        const FaultResponseMask resp = policy_.getResponse(active_[i].code);
        if ((resp & (RESP_STOP_PUMP | RESP_ENTER_LOCKOUT)) != 0U) {
            return true;
        }
    }
    return false;
}

bool FaultManager::hasActiveInhibitStartFault() const {
    for (size_t i = 0U; i < activeCount_; ++i) {
        const FaultResponseMask resp = policy_.getResponse(active_[i].code);
        if ((resp & (RESP_INHIBIT_START | RESP_STOP_PUMP | RESP_ENTER_LOCKOUT)) != 0U) {
            return true;
        }
    }
    return false;
}

bool FaultManager::hasUnacknowledgedCriticalFault() const {
    for (size_t i = 0U; i < activeCount_; ++i) {
        if (active_[i].severity == FaultSeverity::CRITICAL && !active_[i].acknowledged) {
            return true;
        }
    }
    return false;
}

bool FaultManager::areAllLockoutFaultsRecoveryEligible() const {
    for (size_t i = 0U; i < activeCount_; ++i) {
        const FaultResponseMask resp = policy_.getResponse(active_[i].code);
        if (((resp & RESP_ENTER_LOCKOUT) != 0U || active_[i].latched) &&
            !active_[i].recoveryEligible) {
            return false;
        }
    }
    return true;
}

FaultSeverity FaultManager::getHighestActiveSeverity() const {
    const FaultRecord* top = getHighestPriorityActiveFault();
    return (top != nullptr) ? top->severity : FaultSeverity::INFO;
}

FaultConfidence FaultManager::getHighestActiveConfidence() const {
    const FaultRecord* top = getHighestPriorityActiveFault();
    return (top != nullptr) ? top->confidence : FaultConfidence::SUSPECTED;
}

FaultRecoveryAction FaultManager::getRequiredRecoveryAction() const {
    const FaultRecord* top = getHighestPriorityActiveFault();
    if (top == nullptr) {
        return FaultRecoveryAction::NONE;
    }
    return getFaultMetadata(top->code).defaultRecovery;
}

const FaultRecord* FaultManager::getHistoryLatest(size_t indexFromNewest) const {
    if (indexFromNewest >= historyCount_) {
        return nullptr;
    }
    const size_t idx = (historyHead_ + app_config::FAULT_HISTORY_SIZE - 1U - indexFromNewest) %
                       app_config::FAULT_HISTORY_SIZE;
    return &history_[idx];
}

}  // namespace fault
}  // namespace tankview
