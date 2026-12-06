#ifndef TANKVIEW_PRODUCTION_LOGGER_H
#define TANKVIEW_PRODUCTION_LOGGER_H

#include <stddef.h>
#include <stdint.h>

#include "app_config.h"
#include "feature_config.h"

namespace tankview {
namespace diagnostics {

enum class LogLevel : uint8_t {
    OFF   = 0U,
    ERROR = 1U,
    WARN  = 2U,
    INFO  = 3U,
    DEBUG = 4U
};

enum class LogCategory : uint8_t {
    SYSTEM   = 0U,
    SAFETY   = 1U,
    OTA      = 2U,
    AUTH     = 3U,
    RECOVERY = 4U,
    RESOURCE = 5U,
    NETWORK  = 6U
};

struct ProductionLogEntry {
    uint32_t    uptimeSec;
    LogLevel    level;
    LogCategory category;
    char        message[72];
};

// Bounded, zero-heap, secret-redacting production logger (Phase 17 Section 36).
// Never blocks critical control execution and strictly strips secret key/value patterns.
class ProductionLogger {
public:
    ProductionLogger();

    void setRuntimeLevel(LogLevel level);
    LogLevel getRuntimeLevel() const { return runtimeLevel_; }

    void log(LogLevel level, LogCategory category, uint32_t uptimeSec, const char* msg);

    size_t getEntryCount() const { return count_; }
    uint32_t getTotalLogged() const { return totalLogged_; }
    bool getEntry(size_t indexFromOldest, ProductionLogEntry& out) const;
    void clear();

    // Copies src into dst while redacting any sensitive tokens (password=, token=, secret=, key=).
    static void redactMessage(const char* src, char* dst, size_t dstCap);

    static const char* levelName(LogLevel level);
    static const char* categoryName(LogCategory category);

private:
    static bool matchesSensitiveKey(const char* p);

    LogLevel runtimeLevel_;
    ProductionLogEntry ring_[app_config::PROD_LOG_RING_CAPACITY];
    size_t head_;
    size_t count_;
    uint32_t totalLogged_;
};

}  // namespace diagnostics
}  // namespace tankview

#endif  // TANKVIEW_PRODUCTION_LOGGER_H
