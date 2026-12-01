#ifndef TANKVIEW_COMMAND_GATEWAY_H
#define TANKVIEW_COMMAND_GATEWAY_H

#include <stddef.h>
#include <stdint.h>

#ifdef ARDUINO
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#endif

#include "CommandTypes.h"
#include "HalInterfaces.h"
#include "app_config.h"

namespace tankview {
namespace auth { class AuthenticationManager; }
namespace commands {

// Centralized CommandGateway shared by REST API, Web Dashboard, BLE, Mobile App, Cloud & Buttons.
// - Bounded priority queue (CMD_GATEWAY_QUEUE_DEPTH = 8) + bounded result retention (16).
// - Enforces duplicate & expiration checks without blocking HTTP callbacks on Core 1.
// - Never directly energizes physical hardware; Core 1 ControlSafetyTask dequeues and vets
//   through SafetyManager + PumpController.
class CommandGateway {
public:
    explicit CommandGateway(const hal::IClock& clock);
    ~CommandGateway();

    bool init();

    // Called from Core 0 (REST API / Network / future BLE) — returns immediately with commandId
    CommandSubmitOutcome submit(const GatewayCommand& cmd);

    // Called non-blockingly from Core 1 ControlSafetyTask (returns false immediately if locked/empty)
    bool dequeueNext(GatewayCommand& outCmd);

    // Core 1 / executor records transition (EXECUTING -> COMPLETED / REJECTED / FAILED)
    bool updateResult(uint32_t numericId, GatewayCommandState newState,
                      const char* rejectionReason = nullptr, const char* detail = nullptr,
                      uint32_t configRevision = 0U);

    // Periodic expiry sweeper (called from Core 0 NetworkTask)
    void expireStaleCommands();

    // Phase 10: revalidate queued non-emergency commands against active sessions & permissions!
    // Immediately rejects delayed commands whose session expired or was revoked before execution.
    void revalidatePendingAuthorizations(auth::AuthenticationManager* authManager);

    // Asynchronous lookup for GET /api/v1/commands/{id}
    bool findResultById(const char* commandId, CommandResultRecord& outRec) const;
    bool findResultByNumericId(uint32_t numericId, CommandResultRecord& outRec) const;

    // Pop next result awaiting WebSocket broadcast (topic: command.result)
    bool popPendingResultBroadcast(CommandResultRecord& outRec);

    size_t getQueueDepth() const;
    uint32_t getQueueOverflows() const { return queueOverflows_; }
    uint32_t getDuplicatesRejected() const { return duplicatesRejected_; }
    uint32_t getExpiredCount() const { return expiredCount_; }
    uint32_t getTotalSubmitted() const { return totalSubmitted_; }

private:
    bool lock(uint32_t timeoutMs) const;
    void unlock() const;
    bool isDuplicateLocked(const char* dedupKey, hal::TimeMs nowMs) const;
    CommandResultRecord* findResultLocked(uint32_t numericId);
    void upsertResultLocked(const CommandResultRecord& rec);

    const hal::IClock&  clock_;
    bool                initialized_;
    uint32_t            nextNumericId_;

    GatewayCommand      queue_[app_config::CMD_GATEWAY_QUEUE_DEPTH];
    size_t              queueCount_;

    CommandResultRecord results_[app_config::CMD_RESULT_RETENTION_CAPACITY];
    size_t              resultHead_;
    size_t              resultCount_;

    char                recentDedupKeys_[8][24];
    hal::TimeMs         recentDedupMs_[8];
    size_t              recentDedupHead_;

    uint32_t            queueOverflows_;
    uint32_t            duplicatesRejected_;
    uint32_t            expiredCount_;
    uint32_t            totalSubmitted_;

#ifdef ARDUINO
    mutable SemaphoreHandle_t mtx_;
#endif
};

}  // namespace commands
}  // namespace tankview

#endif  // TANKVIEW_COMMAND_GATEWAY_H
