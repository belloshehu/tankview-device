#include "NtpSyncManager.h"

#include <string.h>

#ifdef ARDUINO
#include <Arduino.h>
#include <esp_sntp.h>
#include <time.h>
#endif

namespace tankview {
namespace timesvc {

#ifdef ARDUINO
bool Esp32NtpProvider::startAsyncSync(const char* primaryServer, const char* secondaryServer) {
    if (primaryServer == nullptr || primaryServer[0] == '\0') {
        return false;
    }
    // Maintain UTC internally (0, 0); timezone offset handled explicitly by TimeService!
    configTime(0L, 0, primaryServer,
               (secondaryServer != nullptr && secondaryServer[0] != '\0') ? secondaryServer
                                                                          : nullptr);
    return true;
}

bool Esp32NtpProvider::pollSyncedEpoch(uint64_t& outEpochSec) {
    if (sntp_get_sync_status() == SNTP_SYNC_STATUS_RESET) {
        const time_t nowSec = ::time(nullptr);
        if (nowSec < 1704067200L) {
            return false;
        }
        outEpochSec = static_cast<uint64_t>(nowSec);
        return true;
    }
    const time_t nowSec = ::time(nullptr);
    if (nowSec >= 1704067200L) {
        outEpochSec = static_cast<uint64_t>(nowSec);
        return true;
    }
    return false;
}

void Esp32NtpProvider::stop() {
    if (sntp_enabled()) {
        sntp_stop();
    }
}
#endif

NtpSyncManager::NtpSyncManager(INtpProvider& provider, TimeService& timeService,
                               const hal::IClock& clock)
    : provider_(provider),
      timeService_(timeService),
      clock_(clock),
      enabled_(true),
      syncInProgress_(false),
      immediateRequested_(false),
      syncStartedMs_(0UL),
      lastAttemptMs_(0UL),
      lastSuccessMs_(0UL),
      successCount_(0UL),
      failureCount_(0UL),
      onSyncedFn_(nullptr),
      onSyncedCtx_(nullptr) {
    strncpy(primaryServer_, "pool.ntp.org", sizeof(primaryServer_) - 1U);
    strncpy(secondaryServer_, "time.google.com", sizeof(secondaryServer_) - 1U);
}

void NtpSyncManager::configure(bool enabled, const char* primaryServer,
                               const char* secondaryServer, int16_t tzOffsetMin) {
    enabled_ = enabled;
    if (primaryServer != nullptr && primaryServer[0] != '\0') {
        strncpy(primaryServer_, primaryServer, sizeof(primaryServer_) - 1U);
        primaryServer_[sizeof(primaryServer_) - 1U] = '\0';
    }
    if (secondaryServer != nullptr) {
        strncpy(secondaryServer_, secondaryServer, sizeof(secondaryServer_) - 1U);
        secondaryServer_[sizeof(secondaryServer_) - 1U] = '\0';
    }
    timeService_.setTimezoneOffsetMinutes(tzOffsetMin);
}

void NtpSyncManager::requestImmediateSync() { immediateRequested_ = true; }

void NtpSyncManager::tick(bool networkHasIp) {
    if (!enabled_ || !networkHasIp) {
        if (syncInProgress_) {
            provider_.stop();
            syncInProgress_ = false;
        }
        return;
    }

    const hal::TimeMs nowMs = clock_.millis();

    if (syncInProgress_) {
        uint64_t epochSec = 0ULL;
        if (provider_.pollSyncedEpoch(epochSec)) {
            if (timeService_.setWallClockEpoch(epochSec, TimeSource::NTP_FUTURE, 2UL)) {
                syncInProgress_ = false;
                lastSuccessMs_  = nowMs;
                ++successCount_;
                if (onSyncedFn_ != nullptr) {
                    onSyncedFn_(onSyncedCtx_, epochSec);
                }
                return;
            } else {
                // Implausible/corrupted timestamp rejected cleanly
                provider_.stop();
                syncInProgress_ = false;
                ++failureCount_;
                return;
            }
        }
        // 15 s async NTP timeout
        if ((nowMs - syncStartedMs_) >= 15000UL) {
            provider_.stop();
            syncInProgress_ = false;
            ++failureCount_;
        }
        return;
    }

    const uint32_t intervalMs =
        timeService_.hasValidWallClock()
            ? (app_config::WIFI_NTP_RESYNC_INTERVAL_SEC * 1000UL)
            : (app_config::WIFI_NTP_RETRY_INTERVAL_SEC * 1000UL);

    const bool due = immediateRequested_ || (lastAttemptMs_ == 0UL) ||
                     ((nowMs - lastAttemptMs_) >= intervalMs);
    if (due) {
        immediateRequested_ = false;
        lastAttemptMs_      = nowMs;
        syncStartedMs_      = nowMs;
        syncInProgress_     = provider_.startAsyncSync(primaryServer_, secondaryServer_);
        if (!syncInProgress_) {
            ++failureCount_;
        }
    }
}

}  // namespace timesvc
}  // namespace tankview
