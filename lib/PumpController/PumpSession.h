#ifndef TANKVIEW_PUMP_SESSION_H
#define TANKVIEW_PUMP_SESSION_H

#include <stddef.h>
#include <stdint.h>

#include "HalTypes.h"
#include "PumpCommand.h"
#include "PumpTypes.h"
#include "SensorMeasurement.h"
#include "SensorTypes.h"
#include "app_config.h"
#include "optional_value.h"

namespace tankview {
namespace pump {

// Structured pumping session record prepared for Phase 6 persistence & Phase 7 PredictionEngine.
// Never invents starting/ending water-level percentages for float-switch sessions.
struct PumpSessionRecord {
    uint32_t                     sessionId;
    hal::TimeMs                  startTimestampMs;
    hal::TimeMs                  stopTimestampMs;
    hal::TimeMs                  monotonicDurationMs;
    bool                         wallClockValid;

    PumpMode                     operatingMode;
    PumpCommandSource            commandSource;
    sensors::SensorType          configuredPrimarySensor;
    sensors::SensorType          activeMeasurementSource;
    uint32_t                     sensorConfigRevision;

    PumpTransitionReason         startReason;
    PumpStopReason               stopReason;

    OptionalFloat                startLevelPct;
    OptionalFloat                endLevelPct;
    OptionalFloat                startUncertaintyPct;
    OptionalFloat                endUncertaintyPct;
    OptionalBool                 startFloatActive;
    OptionalBool                 endFloatActive;
    OptionalFloat                estimatedVolumeDeltaLiters;

    sensors::SensorHealthState   sensorHealthAtStart;
    sensors::SensorHealthState   sensorHealthAtStop;
    bool                         sensorSourceChanged;
    bool                         faultEncountered;
    bool                         configChangedDuringSession;
    bool                         simulatedSession;
    bool                         normalCompletion;
    bool                         learningEligible;          // For Phase 7 PredictionEngine
    bool                         physicalOperationVerified; // True only with contactor/flow feedback
};

// Bounded circular in-memory session log (zero dynamic allocation).
class PumpSessionHistory {
public:
    PumpSessionHistory() : head_(0U), count_(0U), totalRecorded_(0U) {}

    void push(const PumpSessionRecord& rec) {
        records_[head_] = rec;
        head_           = (head_ + 1U) % app_config::PUMP_SESSION_HISTORY_SIZE;
        if (count_ < app_config::PUMP_SESSION_HISTORY_SIZE) {
            ++count_;
        }
        ++totalRecorded_;
    }

    size_t count() const { return count_; }
    uint32_t totalRecorded() const { return totalRecorded_; }

    // index 0 = most recent completed session
    const PumpSessionRecord* latest(size_t indexFromNewest = 0U) const {
        if (indexFromNewest >= count_) {
            return nullptr;
        }
        const size_t idx =
            (head_ + app_config::PUMP_SESSION_HISTORY_SIZE - 1U - indexFromNewest) %
            app_config::PUMP_SESSION_HISTORY_SIZE;
        return &records_[idx];
    }

    void clear() {
        head_  = 0U;
        count_ = 0U;
    }

private:
    PumpSessionRecord records_[app_config::PUMP_SESSION_HISTORY_SIZE];
    size_t            head_;
    size_t            count_;
    uint32_t          totalRecorded_;
};

}  // namespace pump
}  // namespace tankview

#endif  // TANKVIEW_PUMP_SESSION_H
