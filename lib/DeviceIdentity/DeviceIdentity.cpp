#include "DeviceIdentity.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#ifdef ARDUINO
#include <esp_system.h>
#endif

#include "version.h"

namespace tankview {
namespace identity {

DeviceIdentityService::DeviceIdentityService() : info_{} {}

void DeviceIdentityService::init(const uint8_t* explicitMac) {
    memset(&info_, 0, sizeof(info_));

    if (explicitMac != nullptr) {
        memcpy(info_.baseMac, explicitMac, 6U);
    } else {
#ifdef ARDUINO
        esp_efuse_mac_get_default(info_.baseMac);
#else
        // Deterministic host fallback MAC for unit tests
        const uint8_t kDefaultHostMac[6] = {0x24U, 0x6FU, 0x28U, 0x8FU, 0x32U, 0xA1U};
        memcpy(info_.baseMac, kDefaultHostMac, 6U);
#endif
    }

    snprintf(info_.deviceId, sizeof(info_.deviceId), "TV-%02X%02X%02X",
             static_cast<unsigned>(info_.baseMac[3]), static_cast<unsigned>(info_.baseMac[4]),
             static_cast<unsigned>(info_.baseMac[5]));

    snprintf(info_.defaultHostname, sizeof(info_.defaultHostname), "tankview-%02x%02x%02x",
             static_cast<unsigned>(info_.baseMac[3]), static_cast<unsigned>(info_.baseMac[4]),
             static_cast<unsigned>(info_.baseMac[5]));

    strncpy(info_.hostname, info_.defaultHostname, sizeof(info_.hostname) - 1U);

    snprintf(info_.apSsid, sizeof(info_.apSsid), "TankView-%02X%02X%02X",
             static_cast<unsigned>(info_.baseMac[3]), static_cast<unsigned>(info_.baseMac[4]),
             static_cast<unsigned>(info_.baseMac[5]));

    strncpy(info_.deviceName, "TankView Home", sizeof(info_.deviceName) - 1U);
    strncpy(info_.firmwareVersion, FW_VERSION_STRING, sizeof(info_.firmwareVersion) - 1U);
    strncpy(info_.hardwareRevision, "V2", sizeof(info_.hardwareRevision) - 1U);
    snprintf(info_.cloudRegistrationId, sizeof(info_.cloudRegistrationId), "tv2-%02x%02x%02x%02x%02x%02x",
             static_cast<unsigned>(info_.baseMac[0]), static_cast<unsigned>(info_.baseMac[1]),
             static_cast<unsigned>(info_.baseMac[2]), static_cast<unsigned>(info_.baseMac[3]),
             static_cast<unsigned>(info_.baseMac[4]), static_cast<unsigned>(info_.baseMac[5]));
}

bool DeviceIdentityService::isValidHostname(const char* hostname) {
    if (hostname == nullptr) {
        return false;
    }
    const size_t len = strlen(hostname);
    if (len < 3U || len > 31U) {
        return false;
    }
    if (!isalnum(static_cast<unsigned char>(hostname[0])) ||
        !isalnum(static_cast<unsigned char>(hostname[len - 1U]))) {
        return false;
    }
    for (size_t i = 0U; i < len; ++i) {
        const unsigned char c = static_cast<unsigned char>(hostname[i]);
        if (!isalnum(c) && c != '-') {
            return false;
        }
    }
    return true;
}

bool DeviceIdentityService::setDeviceName(const char* name) {
    if (name == nullptr) {
        return false;
    }
    const size_t len = strlen(name);
    if (len == 0U || len >= sizeof(info_.deviceName)) {
        return false;
    }
    strncpy(info_.deviceName, name, sizeof(info_.deviceName) - 1U);
    info_.deviceName[sizeof(info_.deviceName) - 1U] = '\0';
    return true;
}

bool DeviceIdentityService::setCustomHostname(const char* hostname) {
    if (!isValidHostname(hostname)) {
        return false;
    }
    const size_t len = strlen(hostname);
    for (size_t i = 0U; i < len && i < sizeof(info_.hostname) - 1U; ++i) {
        info_.hostname[i] = static_cast<char>(tolower(static_cast<unsigned char>(hostname[i])));
    }
    info_.hostname[len < sizeof(info_.hostname) ? len : (sizeof(info_.hostname) - 1U)] = '\0';
    return true;
}

void DeviceIdentityService::resetHostnameToDefault() {
    strncpy(info_.hostname, info_.defaultHostname, sizeof(info_.hostname) - 1U);
    info_.hostname[sizeof(info_.hostname) - 1U] = '\0';
}

}  // namespace identity
}  // namespace tankview
