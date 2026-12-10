#ifndef TANKVIEW_PHYSICAL_AUTHORIZATION_SERVICE_H
#define TANKVIEW_PHYSICAL_AUTHORIZATION_SERVICE_H

#include <stddef.h>
#include <stdint.h>

#include "HalInterfaces.h"
#include "app_config.h"

namespace tankview {
namespace auth {

enum class PhysicalAuthOperation : uint8_t {
    PHYS_OP_NONE = 0,
    PHYS_OP_INITIAL_ADMIN_SETUP,
    PHYS_OP_PASSWORD_RECOVERY,
    PHYS_OP_OWNERSHIP_TRANSFER,
    PHYS_OP_CORRUPTION_RECOVERY,
    PHYS_OP_SECURITY_CONFIG,
    PHYS_OP_BLE_PAIRING,
    PHYS_OP_FIRMWARE_UPDATE,
    PHYS_OP_FACTORY_RESET
};

inline const char* physicalOpToStr(PhysicalAuthOperation op) {
    switch (op) {
        case PhysicalAuthOperation::PHYS_OP_INITIAL_ADMIN_SETUP:
            return "INITIAL_ADMIN_SETUP";
        case PhysicalAuthOperation::PHYS_OP_PASSWORD_RECOVERY:
            return "PASSWORD_RECOVERY";
        case PhysicalAuthOperation::PHYS_OP_OWNERSHIP_TRANSFER:
            return "OWNERSHIP_TRANSFER";
        case PhysicalAuthOperation::PHYS_OP_CORRUPTION_RECOVERY:
            return "CORRUPTION_RECOVERY";
        case PhysicalAuthOperation::PHYS_OP_SECURITY_CONFIG:
            return "SECURITY_CONFIG";
        case PhysicalAuthOperation::PHYS_OP_BLE_PAIRING:
            return "BLE_PAIRING";
        case PhysicalAuthOperation::PHYS_OP_FIRMWARE_UPDATE:
            return "FIRMWARE_UPDATE";
        case PhysicalAuthOperation::PHYS_OP_FACTORY_RESET:
            return "FACTORY_RESET";
        default:
            return "NONE";
    }
}

enum class PhysicalAuthVerifyStatus : uint8_t {
    PVERIFY_OK = 0,
    PVERIFY_NO_ACTIVE_GRANT,
    PVERIFY_WRONG_OPERATION,
    PVERIFY_EXPIRED,
    PVERIFY_CODE_MISMATCH,
    PVERIFY_ATTEMPTS_EXCEEDED
};

// Operation-bound, short-lived, single-use physical authorization service (Phase 10 Sec 29-31).
// - Triggered ONLY via deliberate physical confirmation on GLCD + SW1/SW2.
// - Generates a 6-character CSPRNG challenge displayed EXCLUSIVELY on the GLCD while active.
// - Never uses a predictable or permanent recovery PIN; strictly prevents replay!
class PhysicalAuthorizationService {
public:
    explicit PhysicalAuthorizationService(const hal::IClock& clock);

    // Triggered by deliberate physical confirmation on the device
    bool grantPhysicalAuthorization(PhysicalAuthOperation op,
                                    uint32_t ttlSec = app_config::AUTH_PHYS_CHALLENGE_TTL_SEC);

    // Consumes the single-use challenge ONLY if operation matches, TTL valid & code matches
    PhysicalAuthVerifyStatus consumeAuthorization(PhysicalAuthOperation expectedOp,
                                                  const char* suppliedChallenge);

    void cancel();
    void tick();

    bool isActive() const;
    PhysicalAuthOperation getActiveOperation() const { return activeOp_; }
    uint32_t getRemainingSec() const;

    // ONLY for rendering on the dedicated GLCD physical authorization screen while active!
    bool getActiveChallengeForGlcd(char* outCode, size_t maxLen) const;

private:
    const hal::IClock&    clock_;
    bool                  active_;
    PhysicalAuthOperation activeOp_;
    hal::TimeMs           expiresAtMs_;
    uint8_t               failedAttempts_;
    char                  challengeCode_[8];
};

}  // namespace auth
}  // namespace tankview

#endif  // TANKVIEW_PHYSICAL_AUTHORIZATION_SERVICE_H
