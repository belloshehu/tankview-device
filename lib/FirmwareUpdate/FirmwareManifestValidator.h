#ifndef TANKVIEW_FIRMWARE_MANIFEST_VALIDATOR_H
#define TANKVIEW_FIRMWARE_MANIFEST_VALIDATOR_H

#include <stddef.h>
#include <stdint.h>

#include "FirmwareUpdateTypes.h"
#include "IKeyValueStore.h"

namespace tankview {
namespace ota {

struct ManifestValidationResult {
    bool                valid;
    FirmwareUpdateError error;
    const char*         detail;
};

// Validates release manifest schema, hardware compatibility, partition slot fit,
// schema compatibility, release channel policy, and software security version anti-downgrade floor.
class FirmwareManifestValidator {
public:
    static constexpr const char* kOtaNamespace     = "tv_ota";
    static constexpr const char* kKeyMinSecVersion = "min_sec";

    explicit FirmwareManifestValidator(storage::IKeyValueStore* kv = nullptr);

    void loadSecurityFloor();
    uint32_t getMinSecurityVersionFloor() const { return minSecFloor_; }
    bool updateSecurityFloor(uint32_t newFloor);

    // Parses compact JSON manifest body into outManifest (zero heap allocations).
    static bool parseManifestJson(const char* json, size_t len,
                                  FirmwareReleaseManifest& outManifest);

    // Validates compatibility & anti-downgrade policy.
    // allowAuthorizedRecoveryDowngrade permits recovering to an older semver ONLY if
    // minSecurityVersion >= minSecFloor_ (never silently bypasses security version floor).
    ManifestValidationResult validate(const FirmwareReleaseManifest& m,
                                      uint32_t targetSlotCapacityBytes,
                                      bool productionBuild,
                                      bool allowAuthorizedRecoveryDowngrade = false) const;

    static bool isValidSha256Hex(const char* hex);

private:
    storage::IKeyValueStore* kv_;
    uint32_t                 minSecFloor_;
};

}  // namespace ota
}  // namespace tankview

#endif  // TANKVIEW_FIRMWARE_MANIFEST_VALIDATOR_H
