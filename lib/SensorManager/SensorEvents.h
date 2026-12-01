#ifndef TANKVIEW_SENSOR_EVENTS_H
#define TANKVIEW_SENSOR_EVENTS_H

#include <stddef.h>
#include <stdint.h>

#include "HalTypes.h"
#include "SensorTypes.h"
#include "app_config.h"

namespace tankview {
namespace sensors {

enum class SensorEventType : uint8_t {
    NONE = 0,
    MEASUREMENT_UPDATED,
    SENSOR_INITIALIZED,
    SENSOR_UNAVAILABLE,
    SENSOR_FAULT_DETECTED,
    SENSOR_RECOVERED,
    CALIBRATION_REQUIRED,
    CALIBRATION_UPDATED,
    WATER_LEVEL_THRESHOLD_CROSSED,
    MEASUREMENT_SOURCE_CHANGED,
    SENSOR_DISCREPANCY_DETECTED,
    ALL_MEASUREMENTS_UNAVAILABLE
};

struct SensorEvent {
    SensorEventType   type;
    uint8_t           sensorId;
    SensorType        sensorType;
    SensorSlot        slot;
    SensorHealthState health;
    SensorFaultCode   faultCode;
    hal::TimeMs       timestampMs;
    float             value;  // Optional context (e.g., level % or threshold %)
};

// Fixed-size bounded FIFO ring buffer for sensor events (zero dynamic memory allocation).
class SensorEventQueue {
public:
    SensorEventQueue() : head_(0U), tail_(0U), count_(0U), dropped_(0U) {}

    void push(const SensorEvent& evt) {
        if (count_ >= app_config::SENSOR_EVENT_QUEUE_SIZE) {
            head_ = (head_ + 1U) % app_config::SENSOR_EVENT_QUEUE_SIZE;
            --count_;
            ++dropped_;
        }
        buffer_[tail_] = evt;
        tail_          = (tail_ + 1U) % app_config::SENSOR_EVENT_QUEUE_SIZE;
        ++count_;
    }

    bool pop(SensorEvent& outEvt) {
        if (count_ == 0U) {
            return false;
        }
        outEvt = buffer_[head_];
        head_  = (head_ + 1U) % app_config::SENSOR_EVENT_QUEUE_SIZE;
        --count_;
        return true;
    }

    bool empty() const { return count_ == 0U; }
    size_t size() const { return count_; }
    size_t capacity() const { return app_config::SENSOR_EVENT_QUEUE_SIZE; }
    uint32_t droppedCount() const { return dropped_; }

    void clear() {
        head_  = 0U;
        tail_  = 0U;
        count_ = 0U;
    }

private:
    SensorEvent buffer_[app_config::SENSOR_EVENT_QUEUE_SIZE];
    size_t      head_;
    size_t      tail_;
    size_t      count_;
    uint32_t    dropped_;
};

}  // namespace sensors
}  // namespace tankview

#endif  // TANKVIEW_SENSOR_EVENTS_H
