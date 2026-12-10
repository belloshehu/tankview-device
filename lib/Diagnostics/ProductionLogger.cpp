#include "ProductionLogger.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

namespace tankview {
namespace diagnostics {

namespace {

bool startsWithNoCase(const char* s, const char* prefix) {
    while (*prefix != '\0') {
        if (*s == '\0') {
            return false;
        }
        if (tolower(static_cast<unsigned char>(*s)) !=
            tolower(static_cast<unsigned char>(*prefix))) {
            return false;
        }
        ++s;
        ++prefix;
    }
    return true;
}

}  // namespace

ProductionLogger::ProductionLogger()
    : runtimeLevel_(static_cast<LogLevel>(TANKVIEW_LOG_LEVEL)),
      ring_{},
      head_(0U),
      count_(0U),
      totalLogged_(0UL) {}

void ProductionLogger::setRuntimeLevel(LogLevel level) {
    // Compile-time ceiling: production builds cannot raise verbosity above compile-time max.
    const uint8_t compileCap = static_cast<uint8_t>(TANKVIEW_LOG_LEVEL);
    const uint8_t requested  = static_cast<uint8_t>(level);
    runtimeLevel_ = static_cast<LogLevel>(requested <= compileCap ? requested : compileCap);
}

bool ProductionLogger::matchesSensitiveKey(const char* p) {
    static const char* const kKeys[] = {
        "password=", "passwd=", "pass=", "token=", "secret=", "csrf=", "bearer ", "key=", "psk="
    };
    for (size_t i = 0U; i < sizeof(kKeys) / sizeof(kKeys[0]); ++i) {
        if (startsWithNoCase(p, kKeys[i])) {
            return true;
        }
    }
    return false;
}

void ProductionLogger::redactMessage(const char* src, char* dst, size_t dstCap) {
    if (dst == nullptr || dstCap == 0U) {
        return;
    }
    if (src == nullptr) {
        dst[0] = '\0';
        return;
    }

    size_t di = 0U;
    size_t si = 0U;
    while (src[si] != '\0' && di + 1U < dstCap) {
        if (matchesSensitiveKey(&src[si])) {
            // Copy the key prefix up to '=' or ' ' then replace the value with [REDACTED].
            while (src[si] != '\0' && src[si] != '=' && src[si] != ' ' && di + 1U < dstCap) {
                dst[di++] = src[si++];
            }
            if ((src[si] == '=' || src[si] == ' ') && di + 1U < dstCap) {
                dst[di++] = src[si++];
            }
            static const char kRedacted[] = "[REDACTED]";
            for (size_t r = 0U; kRedacted[r] != '\0' && di + 1U < dstCap; ++r) {
                dst[di++] = kRedacted[r];
            }
            while (src[si] != '\0' && src[si] != ' ' && src[si] != ',' && src[si] != ';' &&
                   src[si] != '&' && src[si] != '\r' && src[si] != '\n') {
                ++si;
            }
        } else {
            const char c = src[si++];
            // Sanitize control characters to prevent log injection.
            dst[di++] = (static_cast<unsigned char>(c) >= 0x20U &&
                         static_cast<unsigned char>(c) != 0x7FU)
                            ? c
                            : ' ';
        }
    }
    dst[di] = '\0';
}

void ProductionLogger::log(LogLevel level, LogCategory category, uint32_t uptimeSec, const char* msg) {
    if (level == LogLevel::OFF ||
        static_cast<uint8_t>(level) > static_cast<uint8_t>(runtimeLevel_)) {
        return;
    }

    ProductionLogEntry& slot = ring_[head_];
    slot.uptimeSec = uptimeSec;
    slot.level     = level;
    slot.category  = category;
    redactMessage(msg, slot.message, sizeof(slot.message));

    head_ = (head_ + 1U) % app_config::PROD_LOG_RING_CAPACITY;
    if (count_ < app_config::PROD_LOG_RING_CAPACITY) {
        ++count_;
    }
    ++totalLogged_;

#ifdef ARDUINO
    if (static_cast<uint8_t>(level) <= static_cast<uint8_t>(LogLevel::WARN) ||
        !TANKVIEW_PROD_BUILD) {
        printf("[%s][%s][%lus] %s\n",
               levelName(level),
               categoryName(category),
               static_cast<unsigned long>(uptimeSec),
               slot.message);
    }
#endif
}

bool ProductionLogger::getEntry(size_t indexFromOldest, ProductionLogEntry& out) const {
    if (indexFromOldest >= count_) {
        return false;
    }
    const size_t oldest =
        (count_ < app_config::PROD_LOG_RING_CAPACITY)
            ? 0U
            : head_;
    const size_t idx = (oldest + indexFromOldest) % app_config::PROD_LOG_RING_CAPACITY;
    out = ring_[idx];
    return true;
}

void ProductionLogger::clear() {
    memset(ring_, 0, sizeof(ring_));
    head_  = 0U;
    count_ = 0U;
}

const char* ProductionLogger::levelName(LogLevel level) {
    switch (level) {
        case LogLevel::ERROR: return "ERR";
        case LogLevel::WARN:  return "WRN";
        case LogLevel::INFO:  return "INF";
        case LogLevel::DEBUG: return "DBG";
        case LogLevel::OFF:
        default:              return "OFF";
    }
}

const char* ProductionLogger::categoryName(LogCategory category) {
    switch (category) {
        case LogCategory::SYSTEM:   return "SYS";
        case LogCategory::SAFETY:   return "SAF";
        case LogCategory::OTA:      return "OTA";
        case LogCategory::AUTH:     return "AUT";
        case LogCategory::RECOVERY: return "REC";
        case LogCategory::RESOURCE: return "RES";
        case LogCategory::NETWORK:  return "NET";
        default:                    return "SYS";
    }
}

}  // namespace diagnostics
}  // namespace tankview
