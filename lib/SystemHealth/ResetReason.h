#ifndef TANKVIEW_RESET_REASON_H
#define TANKVIEW_RESET_REASON_H

#include <stdint.h>

namespace tankview {
namespace syshealth {

enum class SystemResetReason : uint8_t {
    POWER_ON = 0,
    BROWNOUT,
    TASK_WATCHDOG,
    INT_WATCHDOG,
    OTHER_WATCHDOG,
    SOFTWARE,
    PANIC,
    DEEP_SLEEP,
    EXTERNAL_PIN,
    UNKNOWN
};

inline bool isUnexpectedReset(SystemResetReason reason) {
    switch (reason) {
        case SystemResetReason::BROWNOUT:
        case SystemResetReason::TASK_WATCHDOG:
        case SystemResetReason::INT_WATCHDOG:
        case SystemResetReason::OTHER_WATCHDOG:
        case SystemResetReason::PANIC:
        case SystemResetReason::UNKNOWN:
            return true;
        default:
            return false;
    }
}

inline bool isWatchdogOrPanicReset(SystemResetReason reason) {
    return reason == SystemResetReason::TASK_WATCHDOG ||
           reason == SystemResetReason::INT_WATCHDOG ||
           reason == SystemResetReason::OTHER_WATCHDOG ||
           reason == SystemResetReason::PANIC;
}

inline const char* resetReasonToStr(SystemResetReason reason) {
    switch (reason) {
        case SystemResetReason::POWER_ON:
            return "POWER_ON";
        case SystemResetReason::BROWNOUT:
            return "BROWNOUT";
        case SystemResetReason::TASK_WATCHDOG:
            return "TASK_WDT";
        case SystemResetReason::INT_WATCHDOG:
            return "INT_WDT";
        case SystemResetReason::OTHER_WATCHDOG:
            return "OTHER_WDT";
        case SystemResetReason::SOFTWARE:
            return "SOFTWARE";
        case SystemResetReason::PANIC:
            return "PANIC";
        case SystemResetReason::DEEP_SLEEP:
            return "DEEP_SLEEP";
        case SystemResetReason::EXTERNAL_PIN:
            return "EXT_PIN";
        case SystemResetReason::UNKNOWN:
        default:
            return "UNKNOWN";
    }
}

}  // namespace syshealth
}  // namespace tankview

#endif  // TANKVIEW_RESET_REASON_H
