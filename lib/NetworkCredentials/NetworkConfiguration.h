#ifndef TANKVIEW_NETWORK_CONFIGURATION_H
#define TANKVIEW_NETWORK_CONFIGURATION_H

#include <stdint.h>
#include <string.h>

#include "app_config.h"

namespace tankview {
namespace network {

enum class WiFiOperatingMode : uint8_t {
    WIFI_DISABLED = 0,
    STATION,
    ACCESS_POINT,
    AP_STATION
};

inline const char* wifiModeToStr(WiFiOperatingMode m) {
    switch (m) {
        case WiFiOperatingMode::WIFI_DISABLED:
            return "DISABLED";
        case WiFiOperatingMode::STATION:
            return "STA";
        case WiFiOperatingMode::ACCESS_POINT:
            return "AP";
        case WiFiOperatingMode::AP_STATION:
            return "AP+STA";
        default:
            return "UNKNOWN";
    }
}

enum class ApAvailabilityPolicy : uint8_t {
    PROVISIONING_ONLY = 0,  // AP active only during time-limited provisioning
    EXPLICIT_LOCAL_AP,      // Standalone direct local AP / AP+STA mode enabled
    NEVER_AUTO_AP           // Never start AP automatically
};

inline const char* apPolicyToStr(ApAvailabilityPolicy p) {
    switch (p) {
        case ApAvailabilityPolicy::PROVISIONING_ONLY:
            return "PROVISIONING_ONLY";
        case ApAvailabilityPolicy::EXPLICIT_LOCAL_AP:
            return "EXPLICIT_LOCAL_AP";
        case ApAvailabilityPolicy::NEVER_AUTO_AP:
            return "NEVER_AUTO_AP";
        default:
            return "UNKNOWN";
    }
}

struct StaticIpConfig {
    bool    enabled;
    uint8_t ip[4];
    uint8_t gateway[4];
    uint8_t subnet[4];
    uint8_t dnsPrimary[4];
};

// Persisted network & provisioning configuration (Phase 8 Sections 8 & 12).
// Passwords MUST NEVER be copied into telemetry snapshots, historical logs, or serial output.
struct NetworkConfiguration {
    uint32_t             networkConfigRevision;
    WiFiOperatingMode    operatingMode;
    ApAvailabilityPolicy apPolicy;

    bool                 hasStaCredentials;
    char                 staSsid[33];
    char                 staPassword[65];  // Never logged or exposed in telemetry!

    StaticIpConfig       staticIp;

    char                 deviceName[32];
    char                 hostname[32];

    uint8_t              apIp[4];
    uint8_t              apSubnet[4];
    uint8_t              apChannel;
    uint8_t              apMaxClients;
    uint32_t             provisioningTimeoutSec;
    uint32_t             provisioningIdleTimeoutSec;

    bool                 autoReconnectEnabled;
    bool                 firstBootProvisioningEnabled;

    bool                 ntpEnabled;
    char                 ntpServerPrimary[48];
    char                 ntpServerSecondary[48];
    int16_t              timezoneOffsetMinutes;  // UTC offset in minutes (-720..+840); default 0 UTC

    uint8_t              lastSuccessfulChannel;
    char                 lastConnectedSsid[33];

    static NetworkConfiguration createDefault(const char* defaultHostname = "tankview-device") {
        NetworkConfiguration c{};
        c.networkConfigRevision        = 1U;
        c.operatingMode                = WiFiOperatingMode::ACCESS_POINT;
        c.apPolicy                     = ApAvailabilityPolicy::EXPLICIT_LOCAL_AP;
        c.hasStaCredentials            = false;
        c.staticIp.enabled             = false;
        strncpy(c.deviceName, "TankView Home", sizeof(c.deviceName) - 1U);
        if (defaultHostname != nullptr) {
            strncpy(c.hostname, defaultHostname, sizeof(c.hostname) - 1U);
        }
        c.apIp[0]                      = 192U;
        c.apIp[1]                      = 168U;
        c.apIp[2]                      = 4U;
        c.apIp[3]                      = 1U;
        c.apSubnet[0]                  = 255U;
        c.apSubnet[1]                  = 255U;
        c.apSubnet[2]                  = 255U;
        c.apSubnet[3]                  = 0U;
        c.apChannel                    = app_config::WIFI_AP_DEFAULT_CHANNEL;
        c.apMaxClients                 = app_config::WIFI_AP_MAX_CLIENTS;
        c.provisioningTimeoutSec       = app_config::WIFI_PROVISIONING_TIMEOUT_SEC;
        c.provisioningIdleTimeoutSec   = app_config::WIFI_PROVISIONING_IDLE_SEC;
        c.autoReconnectEnabled         = true;
        c.firstBootProvisioningEnabled = false;  // Standalone AP active immediately; CaptivePortal on-demand via GLCD
        c.ntpEnabled                   = true;
        strncpy(c.ntpServerPrimary, "pool.ntp.org", sizeof(c.ntpServerPrimary) - 1U);
        strncpy(c.ntpServerSecondary, "time.google.com", sizeof(c.ntpServerSecondary) - 1U);
        c.timezoneOffsetMinutes        = 0;  // UTC default — never hardcoded to one country
        return c;
    }
};

}  // namespace network
}  // namespace tankview

#endif  // TANKVIEW_NETWORK_CONFIGURATION_H
