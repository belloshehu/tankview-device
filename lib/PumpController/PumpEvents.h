#ifndef TANKVIEW_PUMP_EVENTS_H
#define TANKVIEW_PUMP_EVENTS_H

#include <stddef.h>
#include <stdint.h>

#include "HalTypes.h"
#include "PumpCommand.h"
#include "PumpTypes.h"
#include "SensorTypes.h"
#include "app_config.h"

namespace tankview {
namespace pump {

enum class PumpEventType : uint8_t {
    NONE = 0,
    COMMAND_RECEIVED,
    COMMAND_ACCEPTED,
    COMMAND_REJECTED,
    STATE_CHANGED,
    OPERATING_MODE_CHANGED,
    PRIMARY_SENSOR_CHANGED,
    SECONDARY_SENSOR_CHANGED,
    SENSOR_CONFIG_SAVED,
    SENSOR_CONFIG_FAILED,
    RELAY_ACTIVATION_COMMANDED,
    RELAY_DEACTIVATION_COMMANDED,
    SESSION_STARTED,
    SESSION_COMPLETED,
    RUNTIME_LIMIT_REACHED,
    COOLDOWN_STARTED,
    COOLDOWN_COMPLETED,
    FAULT_LOCKOUT_ENTERED,
    FAULT_LOCKOUT_CLEARED
};

struct PumpEvent {
    PumpEventType         type;
    PumpState             state;
    PumpMode              mode;
    PumpStopReason        stopReason;
    PumpCommandResultCode commandResult;
    sensors::SensorType   sensorType;
    hal::TimeMs           timestampMs;
    uint32_t              value;
};

class PumpEventQueue {
public:
    PumpEventQueue() : head_(0U), tail_(0U), count_(0U), dropped_(0U) {}

    void push(const PumpEvent& evt) {
        if (count_ >= app_config::PUMP_EVENT_QUEUE_SIZE) {
            head_ = (head_ + 1U) % app_config::PUMP_EVENT_QUEUE_SIZE;
            --count_;
            ++dropped_;
        }
        buffer_[tail_] = evt;
        tail_          = (tail_ + 1U) % app_config::PUMP_EVENT_QUEUE_SIZE;
        ++count_;
    }

    bool pop(PumpEvent& outEvt) {
        if (count_ == 0U) {
            return false;
        }
        outEvt = buffer_[head_];
        head_  = (head_ + 1U) % app_config::PUMP_EVENT_QUEUE_SIZE;
        --count_;
        return true;
    }

    bool empty() const { return count_ == 0U; }
    size_t size() const { return count_; }
    uint32_t droppedCount() const { return dropped_; }
    void clear() {
        head_  = 0U;
        tail_  = 0U;
        count_ = 0U;
    }

private:
    PumpEvent buffer_[app_config::PUMP_EVENT_QUEUE_SIZE];
    size_t    head_;
    size_t    tail_;
    size_t    count_;
    uint32_t  dropped_;
};

}  // namespace pump
}  // namespace tankview

#endif  // TANKVIEW_PUMP_EVENTS_H
