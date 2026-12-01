#ifndef TANKVIEW_PUMP_COMMAND_H
#define TANKVIEW_PUMP_COMMAND_H

#include <stddef.h>
#include <stdint.h>

#include "HalTypes.h"
#include "PumpTypes.h"
#include "SensorTypes.h"
#include "app_config.h"

namespace tankview {
namespace pump {

enum class PumpCommandType : uint8_t {
    NONE = 0,
    EMERGENCY_STOP,
    REQUEST_STOP,
    SET_OPERATING_MODE,
    SET_PRIMARY_SENSOR,
    SET_SECONDARY_SENSOR,
    UPDATE_CONFIGURATION,
    RESET_FAULT,
    REQUEST_START
};

enum class PumpCommandSource : uint8_t {
    AUTOMATIC_CONTROLLER = 0,
    PHYSICAL_BUTTON,
    LOCAL_WEB,
    BLE,
    MOBILE_APP,
    CLOUD,
    PREDICTION_ENGINE,
    SAFETY_MANAGER,
    SERVICE_TOOL,
    SYSTEM
};

enum class PumpCommandResultCode : uint8_t {
    ACCEPTED = 0,
    REJECTED,
    ALREADY_RUNNING,
    ALREADY_STOPPED,
    INVALID_CONFIGURATION,
    INVALID_MODE,
    SENSOR_UNAVAILABLE,
    SENSOR_STALE,
    CALIBRATION_REQUIRED,
    INSTALLATION_NOT_VERIFIED,
    CONFIGURATION_IN_PROGRESS,
    SAFETY_LOCKOUT,
    RESTART_DELAY_ACTIVE,
    RUNTIME_LIMIT_EXCEEDED,
    UNAUTHORIZED,
    NOT_READY,
    EXPIRED_COMMAND,
    DUPLICATE_COMMAND
};

struct PumpCommand {
    uint32_t            commandId;
    PumpCommandType     type;
    PumpCommandSource   source;
    hal::TimeMs         timestampMs;
    hal::TimeMs         expiresAtMs;          // 0 = does not expire
    uint32_t            requestedDurationSec; // Required for MANUAL start
    PumpMode            targetMode;           // Used for SET_OPERATING_MODE
    sensors::SensorType targetSensor;         // Used for SET_PRIMARY/SECONDARY_SENSOR
    bool                authorized;
    uint32_t            configRevision;       // 0 = wildcard / current revision
    const char*         reason;

    static PumpCommand makeStart(uint32_t id, PumpCommandSource src, hal::TimeMs nowMs,
                                 uint32_t durationSec = 0UL, bool authorized = true,
                                 const char* reason = "start") {
        PumpCommand c{};
        c.commandId            = id;
        c.type                 = PumpCommandType::REQUEST_START;
        c.source               = src;
        c.timestampMs          = nowMs;
        c.expiresAtMs          = 0U;
        c.requestedDurationSec = durationSec;
        c.authorized           = authorized;
        c.reason               = reason;
        return c;
    }

    static PumpCommand makeStop(uint32_t id, PumpCommandSource src, hal::TimeMs nowMs,
                                const char* reason = "stop") {
        PumpCommand c{};
        c.commandId   = id;
        c.type        = PumpCommandType::REQUEST_STOP;
        c.source      = src;
        c.timestampMs = nowMs;
        c.authorized  = true;
        c.reason      = reason;
        return c;
    }

    static PumpCommand makeEmergencyStop(uint32_t id, PumpCommandSource src, hal::TimeMs nowMs,
                                         const char* reason = "estop") {
        PumpCommand c{};
        c.commandId   = id;
        c.type        = PumpCommandType::EMERGENCY_STOP;
        c.source      = src;
        c.timestampMs = nowMs;
        c.authorized  = true;
        c.reason      = reason;
        return c;
    }

    static PumpCommand makeSetMode(uint32_t id, PumpCommandSource src, hal::TimeMs nowMs,
                                   PumpMode mode, bool authorized = true) {
        PumpCommand c{};
        c.commandId   = id;
        c.type        = PumpCommandType::SET_OPERATING_MODE;
        c.source      = src;
        c.timestampMs = nowMs;
        c.targetMode  = mode;
        c.authorized  = authorized;
        c.reason      = "mode";
        return c;
    }

    static PumpCommand makeResetFault(uint32_t id, PumpCommandSource src, hal::TimeMs nowMs,
                                      bool authorized = true) {
        PumpCommand c{};
        c.commandId   = id;
        c.type        = PumpCommandType::RESET_FAULT;
        c.source      = src;
        c.timestampMs = nowMs;
        c.authorized  = authorized;
        c.reason      = "fault_reset";
        return c;
    }
};

struct PumpCommandResult {
    uint32_t              commandId;
    PumpCommandResultCode code;
    const char*           detail;
};

// Deterministic command priority (smaller number = higher priority, Phase 4 Section 19).
inline uint8_t commandPriorityRank(const PumpCommand& cmd) {
    if (cmd.type == PumpCommandType::EMERGENCY_STOP) {
        return 1U;
    }
    if (cmd.type == PumpCommandType::REQUEST_STOP) {
        return (cmd.source == PumpCommandSource::SAFETY_MANAGER) ? 2U : 3U;
    }
    if (cmd.type == PumpCommandType::SET_OPERATING_MODE && cmd.targetMode == PumpMode::OFF) {
        return 4U;
    }
    if (cmd.type == PumpCommandType::SET_PRIMARY_SENSOR ||
        cmd.type == PumpCommandType::SET_SECONDARY_SENSOR ||
        cmd.type == PumpCommandType::UPDATE_CONFIGURATION) {
        return 5U;
    }
    if (cmd.type == PumpCommandType::RESET_FAULT || cmd.type == PumpCommandType::SET_OPERATING_MODE) {
        return 6U;
    }
    if (cmd.type == PumpCommandType::REQUEST_START) {
        if (cmd.source == PumpCommandSource::PREDICTION_ENGINE) {
            return 9U;
        }
        if (cmd.source == PumpCommandSource::AUTOMATIC_CONTROLLER) {
            return 8U;
        }
        return 7U;  // Valid manual start
    }
    return 10U;
}

// Bounded priority-arbitrated command queue (zero dynamic allocation).
class PumpCommandQueue {
public:
    PumpCommandQueue() : count_(0U), dropped_(0U) {}

    bool enqueue(const PumpCommand& cmd) {
        if (count_ >= app_config::PUMP_COMMAND_QUEUE_SIZE) {
            // If incoming command has strictly higher priority than lowest-priority queued item,
            // evict the lowest-priority item so stops/E-stops can NEVER be blocked by full queues.
            size_t worstIdx   = 0U;
            uint8_t worstRank = commandPriorityRank(items_[0]);
            for (size_t i = 1U; i < count_; ++i) {
                const uint8_t r = commandPriorityRank(items_[i]);
                if (r > worstRank) {
                    worstRank = r;
                    worstIdx  = i;
                }
            }
            if (commandPriorityRank(cmd) >= worstRank) {
                ++dropped_;
                return false;
            }
            items_[worstIdx] = cmd;
            ++dropped_;
            return true;
        }
        items_[count_++] = cmd;
        return true;
    }

    bool popHighestPriority(PumpCommand& outCmd) {
        if (count_ == 0U) {
            return false;
        }
        size_t bestIdx   = 0U;
        uint8_t bestRank = commandPriorityRank(items_[0]);
        for (size_t i = 1U; i < count_; ++i) {
            const uint8_t r = commandPriorityRank(items_[i]);
            if (r < bestRank) {
                bestRank = r;
                bestIdx  = i;
            }
        }
        outCmd = items_[bestIdx];
        for (size_t i = bestIdx + 1U; i < count_; ++i) {
            items_[i - 1U] = items_[i];
        }
        --count_;
        return true;
    }

    void cancelPendingStarts() {
        size_t writeIdx = 0U;
        for (size_t i = 0U; i < count_; ++i) {
            if (items_[i].type != PumpCommandType::REQUEST_START) {
                items_[writeIdx++] = items_[i];
            }
        }
        count_ = writeIdx;
    }

    bool empty() const { return count_ == 0U; }
    size_t size() const { return count_; }
    uint32_t droppedCount() const { return dropped_; }
    void clear() { count_ = 0U; }

private:
    PumpCommand items_[app_config::PUMP_COMMAND_QUEUE_SIZE];
    size_t      count_;
    uint32_t    dropped_;
};

}  // namespace pump
}  // namespace tankview

#endif  // TANKVIEW_PUMP_COMMAND_H
