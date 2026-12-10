#ifndef TANKVIEW_DEVICE_IDENTITY_H
#define TANKVIEW_DEVICE_IDENTITY_H

#include <stddef.h>
#include <stdint.h>

namespace tankview {

namespace storage {
class IKeyValueStore;
}

namespace identity {

// Future Phase 19 cloud/Firebase registration readiness record (zero Firebase code in Phase 17).
// Separated from public MAC address and manufacturing serial number so public IDs are never secrets.
struct CloudIdentityReadiness {
    bool     claimed;
    uint32_t claimEpoch;
    char     cloudRegistrationId[32];      // Opaque registration handle (empty until provisioned/claimed)
    char     attestationFingerprint[65];   // Optional SHA-256 hex of per-device TLS/identity cert
};

struct DeviceIdentityInfo {
    char     deviceId[16];                 // e.g. "TV-8F32A1" (public hardware-derived; NOT an auth secret!)
    char     productModel[24];             // e.g. "TankView 2.0"
    char     serialNumber[24];             // Manufacturing serial (immutable tv_mfg/serial; NOT an auth secret!)
    char     manufacturingBatch[16];       // Optional manufacturing batch ID (tv_mfg/batch)
    char     deviceName[32];               // User-configurable friendly name (default "TankView Home")
    char     defaultHostname[32];          // e.g. "tankview-8f32a1"
    char     hostname[32];                 // Active validated RFC-1123 lowercase hostname
    char     apSsid[33];                   // e.g. "TankView-8F32A1"
    char     firmwareVersion[24];          // Semantic version (e.g. "2.0.0-p17")
    char     buildId[24];                  // Sanitized build identifier
    char     gitCommit[12];                // Short git commit hash
    char     releaseChannel[12];           // dev / hwtest / staging / prod
    char     hardwareRevision[12];         // e.g. "V2"
    uint32_t securityVersion;              // Monotonic software security version
    uint16_t configSchemaVersion;          // Active config schema version
    uint16_t storageSchemaVersion;         // Active storage schema version
    uint8_t  bleProtocolVersion;           // Active BLE protocol version
    char     cloudRegistrationId[32];      // Legacy compat alias; mirrors cloud.cloudRegistrationId
    CloudIdentityReadiness cloud;          // Phase 19 Firebase registration readiness
    uint8_t  baseMac[6];
};

// Stable hardware-derived & manufacturing device identity service.
// Guarantees stable identifiers across firmware updates and factory resets, and explicitly
// NEVER treats MAC addresses, device IDs, or serial numbers as authentication secrets.
class DeviceIdentityService {
public:
    DeviceIdentityService();

    // Initializes identity from ESP32 factory base eFuse MAC (or explicit 6-byte MAC in host tests)
    // and optionally loads immutable manufacturing fields from NVS namespace "tv_mfg".
    void init(const uint8_t* explicitMac = nullptr, storage::IKeyValueStore* kv = nullptr);

    // One-time manufacturing provisioning (immutable once provisioned unless overwrite=true in factory bench).
    bool provisionManufacturingData(storage::IKeyValueStore* kv,
                                    const char* serialNumber,
                                    const char* hardwareRevision,
                                    const char* batchId,
                                    bool allowOverwrite = false);

    // Cloud readiness hooks (for Phase 19; ownership transfer/factory reset calls clearCloudClaim()).
    bool setAttestationFingerprint(const char* sha256Hex);
    void clearCloudClaim(storage::IKeyValueStore* kv = nullptr);

    bool setDeviceName(const char* name);
    bool setCustomHostname(const char* hostname);
    void resetHostnameToDefault();

    static bool isValidHostname(const char* hostname);
    static bool isValidSerialNumber(const char* serial);

    const DeviceIdentityInfo& getInfo() const { return info_; }
    const char* getDeviceId() const { return info_.deviceId; }
    const char* getSerialNumber() const { return info_.serialNumber; }
    const char* getHostname() const { return info_.hostname; }
    const char* getApSsid() const { return info_.apSsid; }

private:
    static constexpr const char* kMfgNamespace   = "tv_mfg";
    static constexpr const char* kKeySerial      = "serial";
    static constexpr const char* kKeyHwRev       = "hwrev";
    static constexpr const char* kKeyBatch       = "batch";
    static constexpr const char* kKeyClaimEpoch  = "clm_ep";

    DeviceIdentityInfo info_;
};

}  // namespace identity
}  // namespace tankview

#endif  // TANKVIEW_DEVICE_IDENTITY_H
