#ifndef TANKVIEW_TIME_SERVICE_H
#define TANKVIEW_TIME_SERVICE_H

#include <stdint.h>

#include "HalInterfaces.h"
#include "IKeyValueStore.h"
#include "TimeTypes.h"

namespace tankview {
namespace timesvc {

// Offline-capable TimeService (Phase 6 Section 17).
// - Persists and increments bootId across restarts so monotonic timestamps from different boots
//   are NEVER combined as a single continuous clock.
// - Never invents calendar dates when wall-clock time is unavailable.
// - Prepares clean sync hooks for future NTP, User, Mobile App, and optional External RTC.
class TimeService {
public:
    static constexpr const char* kKvNamespace = "tv_meta";
    static constexpr const char* kKeyBootId   = "boot_id";

    TimeService(const hal::IClock& clock, storage::IKeyValueStore* kv = nullptr);

    void init();

    // Update wall-clock time from a validated external source (user, mobile app, NTP, future RTC).
    // Maintains UTC internally; NEVER alters monotonic safety/pump timers!
    bool setWallClockEpoch(uint64_t epochSec, TimeSource source, uint32_t uncertaintySec = 5UL);
    void invalidateWallClock();

    // Configurable timezone offset in minutes from UTC (-720..+840); never hardcoded to one country
    bool setTimezoneOffsetMinutes(int16_t offsetMinutes);
    int16_t getTimezoneOffsetMinutes() const { return timezoneOffsetMinutes_; }

    TimeStampRecord now() const;
    uint32_t getBootId() const { return bootId_; }
    hal::TimeMs getUptimeMs() const { return clock_.millis() - bootMonotonicMs_; }
    bool hasValidWallClock() const { return wallClockSynced_; }
    TimeValidity getValidity() const {
        return wallClockSynced_ ? TimeValidity::VALID_SYNCED : TimeValidity::UNSYNCHRONIZED;
    }
    TimeSource getSource() const { return source_; }
    uint32_t getUncertaintySec() const { return uncertaintySec_; }
    uint64_t getLastSyncEpochSec() const { return syncBaseEpochSec_; }
    uint32_t getSyncAgeSec() const {
        return wallClockSynced_ ? ((clock_.millis() - syncBaseMonoMs_) / 1000UL) : 0UL;
    }

    // Reconstructs an earlier timestamp strictly within the SAME boot once wall-clock sync arrives.
    // Returns false across power interruptions (bootId != currentBootId) — never invents outage time!
    bool reconstructSameBootEpoch(uint32_t recordBootId, hal::TimeMs recordMonoMs,
                                  uint64_t& outEpochSec, uint32_t& outUncertaintySec) const;

    // Safe duration computation: ONLY valid when both timestamps share the same bootId
    // OR both have valid wall-clock timestamps.
    static bool computeDurationMs(const TimeStampRecord& start, const TimeStampRecord& end,
                                  uint64_t& outDurationMs);

private:
    const hal::IClock&       clock_;
    storage::IKeyValueStore* kv_;
    uint32_t                 bootId_;
    hal::TimeMs              bootMonotonicMs_;
    bool                     wallClockSynced_;
    uint64_t                 syncBaseEpochSec_;
    hal::TimeMs              syncBaseMonoMs_;
    TimeSource               source_;
    uint32_t                 uncertaintySec_;
    int16_t                  timezoneOffsetMinutes_;
};

}  // namespace timesvc
}  // namespace tankview

#endif  // TANKVIEW_TIME_SERVICE_H
