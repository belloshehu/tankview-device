#ifndef TANKVIEW_DEVICE_IDENTITY_H
#define TANKVIEW_DEVICE_IDENTITY_H

#include <stddef.h>
#include <stdint.h>

namespace tankview {
namespace identity {

struct DeviceIdentityInfo {
    char    deviceId[16];           // e.g. "TV-8F32A1" (hardware-derived; NOT an auth secret!)
    char    deviceName[32];         // User-configurable friendly name (default "TankView Home")
    char    defaultHostname[32];    // e.g. "tankview-8f32a1"
    char    hostname[32];           // Active validated RFC-1123 lowercase hostname
    char    apSsid[33];             // e.g. "TankView-8F32A1"
    char    firmwareVersion[24];    // e.g. "2.0.0-p8"
    char    hardwareRevision[12];   // e.g. "V2"
    char    cloudRegistrationId[32]; // Prepared for future Phase 19 Firebase registration
    uint8_t baseMac[6];
};

// Stable hardware-derived device identity service (Phase 8 Section 7).
// Guarantees stable identifiers across firmware updates and explicitly NEVER treats
// a MAC address or device identifier as an authentication secret.
class DeviceIdentityService {
public:
    DeviceIdentityService();

    // Initializes identity from ESP32 factory base eFuse MAC (or explicit 6-byte MAC in host tests).
    void init(const uint8_t* explicitMac = nullptr);

    bool setDeviceName(const char* name);
    bool setCustomHostname(const char* hostname);
    void resetHostnameToDefault();

    static bool isValidHostname(const char* hostname);

    const DeviceIdentityInfo& getInfo() const { return info_; }
    const char* getDeviceId() const { return info_.deviceId; }
    const char* getHostname() const { return info_.hostname; }
    const char* getApSsid() const { return info_.apSsid; }

private:
    DeviceIdentityInfo info_;
};

}  // namespace identity
}  // namespace tankview

#endif  // TANKVIEW_DEVICE_IDENTITY_H
