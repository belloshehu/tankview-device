#include "CommandGateway.h"

#include <stdio.h>
#include <string.h>

#include "AuthenticationManager.h"

namespace tankview {
namespace commands {

CommandGateway::CommandGateway(const hal::IClock& clock)
    : clock_(clock),
      initialized_(false),
      nextNumericId_(1001UL),
      queueCount_(0U),
      resultHead_(0U),
      resultCount_(0U),
      recentDedupHead_(0U),
      queueOverflows_(0UL),
      duplicatesRejected_(0UL),
      expiredCount_(0UL),
      totalSubmitted_(0UL)
#ifdef ARDUINO
      ,
      mtx_(nullptr)
#endif
{
    memset(queue_, 0, sizeof(queue_));
    memset(results_, 0, sizeof(results_));
    memset(recentDedupKeys_, 0, sizeof(recentDedupKeys_));
    memset(recentDedupMs_, 0, sizeof(recentDedupMs_));
}

CommandGateway::~CommandGateway() {
#ifdef ARDUINO
    if (mtx_ != nullptr) {
        vSemaphoreDelete(mtx_);
        mtx_ = nullptr;
    }
#endif
}

bool CommandGateway::init() {
#ifdef ARDUINO
    if (mtx_ == nullptr) {
        mtx_ = xSemaphoreCreateMutex();
        if (mtx_ == nullptr) {
            return false;
        }
    }
#endif
    initialized_ = true;
    return true;
}

bool CommandGateway::lock(uint32_t timeoutMs) const {
#ifdef ARDUINO
    if (mtx_ == nullptr) {
        return false;
    }
    return xSemaphoreTake(mtx_, pdMS_TO_TICKS(timeoutMs)) == pdTRUE;
#else
    (void)timeoutMs;
    return true;
#endif
}

void CommandGateway::unlock() const {
#ifdef ARDUINO
    if (mtx_ != nullptr) {
        xSemaphoreGive(mtx_);
    }
#endif
}

bool CommandGateway::isDuplicateLocked(const char* dedupKey, hal::TimeMs nowMs) const {
    if (dedupKey == nullptr || dedupKey[0] == '\0') {
        return false;
    }
    for (size_t i = 0U; i < 8U; ++i) {
        if (recentDedupKeys_[i][0] != '\0' && strcmp(recentDedupKeys_[i], dedupKey) == 0 &&
            (nowMs - recentDedupMs_[i]) < 60000UL) {
            return true;
        }
    }
    return false;
}

CommandResultRecord* CommandGateway::findResultLocked(uint32_t numericId) {
    for (size_t i = 0U; i < resultCount_; ++i) {
        const size_t idx = (resultHead_ + i) % app_config::CMD_RESULT_RETENTION_CAPACITY;
        if (results_[idx].numericId == numericId) {
            return &results_[idx];
        }
    }
    return nullptr;
}

void CommandGateway::upsertResultLocked(const CommandResultRecord& rec) {
    CommandResultRecord* existing = findResultLocked(rec.numericId);
    if (existing != nullptr) {
        *existing = rec;
        return;
    }
    if (resultCount_ >= app_config::CMD_RESULT_RETENTION_CAPACITY) {
        resultHead_ = (resultHead_ + 1U) % app_config::CMD_RESULT_RETENTION_CAPACITY;
        --resultCount_;
    }
    const size_t idx = (resultHead_ + resultCount_) % app_config::CMD_RESULT_RETENTION_CAPACITY;
    results_[idx]    = rec;
    ++resultCount_;
}

CommandSubmitOutcome CommandGateway::submit(const GatewayCommand& inCmd) {
    CommandSubmitOutcome out{};
    if (!initialized_) {
        out.accepted   = false;
        out.httpStatus = 503U;
        out.state      = GatewayCommandState::GSTATE_FAILED;
        out.errorCode  = "COMMAND_GATEWAY_UNAVAILABLE";
        out.message    = "Command gateway is not initialized";
        return out;
    }

    const hal::TimeMs nowMs = clock_.millis();
    if (inCmd.expiresAtMs != 0UL && static_cast<int32_t>(nowMs - inCmd.expiresAtMs) >= 0) {
        ++expiredCount_;
        out.accepted   = false;
        out.httpStatus = 422U;
        out.state      = GatewayCommandState::GSTATE_EXPIRED;
        out.errorCode  = "COMMAND_EXPIRED";
        out.message    = "Command expiration timestamp already elapsed";
        return out;
    }

    if (!lock(5U)) {
        out.accepted   = false;
        out.httpStatus = 503U;
        out.state      = GatewayCommandState::GSTATE_FAILED;
        out.errorCode  = "COMMAND_GATEWAY_BUSY";
        out.message    = "Command gateway temporarily busy";
        return out;
    }

    if (isDuplicateLocked(inCmd.clientDedupKey, nowMs)) {
        ++duplicatesRejected_;
        unlock();
        out.accepted   = false;
        out.httpStatus = 409U;
        out.state      = GatewayCommandState::GSTATE_REJECTED;
        out.errorCode  = "DUPLICATE_COMMAND";
        out.message    = "Duplicate command identifier rejected";
        return out;
    }

    GatewayCommand cmd = inCmd;
    cmd.numericId      = nextNumericId_++;
    snprintf(cmd.commandId, sizeof(cmd.commandId), "cmd-%lu",
             static_cast<unsigned long>(cmd.numericId));
    cmd.createdAtMs = nowMs;
    if (cmd.expiresAtMs == 0UL) {
        cmd.expiresAtMs = nowMs + app_config::CMD_DEFAULT_EXPIRY_MS;
    }
    // Enforce command priority hierarchy (E-stop = 0, stop = 1, normal = 2)
    if (cmd.type == GatewayCommandType::GCMD_PUMP_EMERGENCY_STOP) {
        cmd.priority = 0U;
    } else if (cmd.type == GatewayCommandType::GCMD_PUMP_STOP) {
        cmd.priority = 1U;
    } else {
        cmd.priority = 2U;
    }

    // Queue capacity check (higher-priority E-stop/stop can evict lowest-priority tail entry!)
    if (queueCount_ >= app_config::CMD_GATEWAY_QUEUE_DEPTH) {
        if (cmd.priority <= 1U && queue_[queueCount_ - 1U].priority > cmd.priority) {
            // Evict lowest-priority normal command & mark it FAILED
            const uint32_t evictedId = queue_[queueCount_ - 1U].numericId;
            CommandResultRecord* er  = findResultLocked(evictedId);
            if (er != nullptr) {
                er->state            = GatewayCommandState::GSTATE_FAILED;
                er->updatedAtMs      = nowMs;
                er->broadcastPending = true;
                strncpy(er->rejectionReason, "PREEMPTED_BY_STOP", sizeof(er->rejectionReason) - 1U);
            }
            --queueCount_;
            ++queueOverflows_;
        } else {
            ++queueOverflows_;
            unlock();
            out.accepted   = false;
            out.httpStatus = 503U;
            out.state      = GatewayCommandState::GSTATE_REJECTED;
            out.errorCode  = "COMMAND_QUEUE_FULL";
            out.message    = "Command queue capacity reached";
            return out;
        }
    }

    // Priority-ordered insertion (stable FIFO within same priority)
    size_t insertPos = queueCount_;
    while (insertPos > 0U && queue_[insertPos - 1U].priority > cmd.priority) {
        queue_[insertPos] = queue_[insertPos - 1U];
        --insertPos;
    }
    queue_[insertPos] = cmd;
    ++queueCount_;
    ++totalSubmitted_;

    if (cmd.clientDedupKey[0] != '\0') {
        strncpy(recentDedupKeys_[recentDedupHead_], cmd.clientDedupKey,
                sizeof(recentDedupKeys_[0]) - 1U);
        recentDedupKeys_[recentDedupHead_][sizeof(recentDedupKeys_[0]) - 1U] = '\0';
        recentDedupMs_[recentDedupHead_] = nowMs;
        recentDedupHead_                 = (recentDedupHead_ + 1U) % 8U;
    }

    CommandResultRecord res{};
    res.numericId        = cmd.numericId;
    strncpy(res.commandId, cmd.commandId, sizeof(res.commandId) - 1U);
    res.type             = cmd.type;
    res.source           = cmd.source;
    res.state            = GatewayCommandState::GSTATE_QUEUED;
    res.createdAtMs      = nowMs;
    res.updatedAtMs      = nowMs;
    res.configRevision   = cmd.expectedConfigRevision;
    res.broadcastPending = false;
    upsertResultLocked(res);

    unlock();

    out.accepted   = true;
    out.httpStatus = 202U;
    out.numericId  = cmd.numericId;
    strncpy(out.commandId, cmd.commandId, sizeof(out.commandId) - 1U);
    out.state     = GatewayCommandState::GSTATE_QUEUED;
    out.errorCode = nullptr;
    out.message   = "Command queued for execution";
    return out;
}

bool CommandGateway::dequeueNext(GatewayCommand& outCmd) {
    if (!initialized_ || !lock(0U)) {  // Non-blocking for Core 1 ControlSafetyTask!
        return false;
    }
    const hal::TimeMs nowMs = clock_.millis();
    while (queueCount_ > 0U) {
        GatewayCommand front = queue_[0];
        for (size_t i = 1U; i < queueCount_; ++i) {
            queue_[i - 1U] = queue_[i];
        }
        --queueCount_;

        if (front.expiresAtMs != 0UL && static_cast<int32_t>(nowMs - front.expiresAtMs) >= 0) {
            ++expiredCount_;
            CommandResultRecord* rec = findResultLocked(front.numericId);
            if (rec != nullptr) {
                rec->state            = GatewayCommandState::GSTATE_EXPIRED;
                rec->updatedAtMs      = nowMs;
                rec->broadcastPending = true;
                strncpy(rec->rejectionReason, "COMMAND_EXPIRED", sizeof(rec->rejectionReason) - 1U);
            }
            continue;
        }

        CommandResultRecord* rec = findResultLocked(front.numericId);
        if (rec != nullptr) {
            rec->state       = GatewayCommandState::GSTATE_EXECUTING;
            rec->updatedAtMs = nowMs;
        }
        outCmd = front;
        unlock();
        return true;
    }
    unlock();
    return false;
}

bool CommandGateway::updateResult(uint32_t numericId, GatewayCommandState newState,
                                  const char* rejectionReason, const char* detail,
                                  uint32_t configRevision) {
    if (!initialized_ || !lock(2U)) {
        return false;
    }
    CommandResultRecord* rec = findResultLocked(numericId);
    if (rec == nullptr) {
        unlock();
        return false;
    }
    rec->state            = newState;
    rec->updatedAtMs      = clock_.millis();
    rec->broadcastPending = true;
    if (configRevision != 0U) {
        rec->configRevision = configRevision;
    }
    if (rejectionReason != nullptr) {
        strncpy(rec->rejectionReason, rejectionReason, sizeof(rec->rejectionReason) - 1U);
        rec->rejectionReason[sizeof(rec->rejectionReason) - 1U] = '\0';
    }
    if (detail != nullptr) {
        strncpy(rec->detail, detail, sizeof(rec->detail) - 1U);
        rec->detail[sizeof(rec->detail) - 1U] = '\0';
    }
    unlock();
    return true;
}

void CommandGateway::expireStaleCommands() {
    if (!initialized_ || !lock(2U)) {
        return;
    }
    const hal::TimeMs nowMs = clock_.millis();
    size_t writeIdx         = 0U;
    for (size_t i = 0U; i < queueCount_; ++i) {
        if (queue_[i].expiresAtMs != 0UL &&
            static_cast<int32_t>(nowMs - queue_[i].expiresAtMs) >= 0) {
            ++expiredCount_;
            CommandResultRecord* rec = findResultLocked(queue_[i].numericId);
            if (rec != nullptr) {
                rec->state            = GatewayCommandState::GSTATE_EXPIRED;
                rec->updatedAtMs      = nowMs;
                rec->broadcastPending = true;
                strncpy(rec->rejectionReason, "COMMAND_EXPIRED", sizeof(rec->rejectionReason) - 1U);
            }
        } else {
            if (writeIdx != i) {
                queue_[writeIdx] = queue_[i];
            }
            ++writeIdx;
        }
    }
    queueCount_ = writeIdx;
    unlock();
}

void CommandGateway::revalidatePendingAuthorizations(auth::AuthenticationManager* authManager) {
    if (!initialized_ || authManager == nullptr || !lock(2U)) {
        return;
    }
    const hal::TimeMs nowMs = clock_.millis();
    size_t writeIdx         = 0U;
    for (size_t i = 0U; i < queueCount_; ++i) {
        const GatewayCommand& cmd = queue_[i];
        bool stillValid           = true;

        // Physical button & system E-stop NEVER require remote network session revalidation!
        if (cmd.source != GatewayCommandSource::GSRC_PHYSICAL_BUTTON &&
            cmd.source != GatewayCommandSource::GSRC_SYSTEM && !cmd.auth.isMockAuth &&
            cmd.type != GatewayCommandType::GCMD_PUMP_EMERGENCY_STOP) {
            if (!cmd.auth.authenticated || cmd.auth.sessionId[0] == '\0') {
                stillValid = false;
            } else {
                const auth::SessionValidationResult vr =
                    authManager->revalidateSessionId(cmd.auth.sessionId, false);
                if (!vr.valid || vr.session.credentialRevision != cmd.auth.credentialRevision) {
                    stillValid = false;
                } else if (cmd.requiredPermission != 0U) {
                    const auto perm = static_cast<auth::Permission>(cmd.requiredPermission);
                    if (!auth::AuthorizationManager::hasPermission(vr.session.role, perm)) {
                        stillValid = false;
                    }
                }
            }
        }

        if (!stillValid) {
            CommandResultRecord* rec = findResultLocked(cmd.numericId);
            if (rec != nullptr) {
                rec->state            = GatewayCommandState::GSTATE_REJECTED;
                rec->updatedAtMs      = nowMs;
                rec->broadcastPending = true;
                strncpy(rec->rejectionReason, "SESSION_REVOKED_OR_EXPIRED",
                        sizeof(rec->rejectionReason) - 1U);
            }
        } else {
            if (writeIdx != i) {
                queue_[writeIdx] = queue_[i];
            }
            ++writeIdx;
        }
    }
    queueCount_ = writeIdx;
    unlock();
}

bool CommandGateway::findResultById(const char* commandId, CommandResultRecord& outRec) const {
    if (!initialized_ || commandId == nullptr || !lock(5U)) {
        return false;
    }
    for (size_t i = 0U; i < resultCount_; ++i) {
        const size_t idx = (resultHead_ + i) % app_config::CMD_RESULT_RETENTION_CAPACITY;
        if (strcmp(results_[idx].commandId, commandId) == 0) {
            outRec = results_[idx];
            unlock();
            return true;
        }
    }
    unlock();
    return false;
}

bool CommandGateway::findResultByNumericId(uint32_t numericId, CommandResultRecord& outRec) const {
    if (!initialized_ || !lock(5U)) {
        return false;
    }
    for (size_t i = 0U; i < resultCount_; ++i) {
        const size_t idx = (resultHead_ + i) % app_config::CMD_RESULT_RETENTION_CAPACITY;
        if (results_[idx].numericId == numericId) {
            outRec = results_[idx];
            unlock();
            return true;
        }
    }
    unlock();
    return false;
}

bool CommandGateway::popPendingResultBroadcast(CommandResultRecord& outRec) {
    if (!initialized_ || !lock(2U)) {
        return false;
    }
    for (size_t i = 0U; i < resultCount_; ++i) {
        const size_t idx = (resultHead_ + i) % app_config::CMD_RESULT_RETENTION_CAPACITY;
        if (results_[idx].broadcastPending) {
            results_[idx].broadcastPending = false;
            outRec                         = results_[idx];
            unlock();
            return true;
        }
    }
    unlock();
    return false;
}

size_t CommandGateway::getQueueDepth() const {
    if (!initialized_ || !lock(2U)) {
        return 0U;
    }
    const size_t d = queueCount_;
    unlock();
    return d;
}

}  // namespace commands
}  // namespace tankview
