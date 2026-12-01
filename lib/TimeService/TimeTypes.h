#ifndef TANKVIEW_TIME_TYPES_H
#define TANKVIEW_TIME_TYPES_H

#include <stdint.h>

#include "HalTypes.h"

namespace tankview {
namespace timesvc {

enum class TimeValidity : uint8_t {
    UNAVAILABLE = 0,
    UNSYNCHRONIZED,   // Monotonic + bootId only; wall-clock date unavailable
    VALID_SYNCED      // Valid absolute wall-clock Unix epoch seconds available
};

enum class TimeSource : uint8_t {
    NONE = 0,
    MONOTONIC_ONLY,
    USER_MANUAL,
    MOBILE_APP,
    NTP_FUTURE,
    EXTERNAL_RTC_FUTURE
};

struct TimeStampRecord {
    uint32_t     bootId;
    hal::TimeMs  monotonicMs;
    uint64_t     wallClockEpochSec;  // 0 when validity != VALID_SYNCED
    TimeValidity validity;
    TimeSource   source;
    uint32_t     uncertaintySec;

    bool hasValidWallClock() const {
        return validity == TimeValidity::VALID_SYNCED && wallClockEpochSec > 0ULL;
    }
};

inline const char* timeValidityToStr(TimeValidity v) {
    switch (v) {
        case TimeValidity::VALID_SYNCED:
            return "SYNCED";
        case TimeValidity::UNSYNCHRONIZED:
            return "MONO_ONLY";
        case TimeValidity::UNAVAILABLE:
        default:
            return "UNAVAIL";
    }
}

}  // namespace timesvc
}  // namespace tankview

#endif  // TANKVIEW_TIME_TYPES_H
