#include "PhysicalAuthorizationService.h"

#include <string.h>

#include "CryptoRng.h"

namespace tankview {
namespace auth {

PhysicalAuthorizationService::PhysicalAuthorizationService(const hal::IClock& clock)
    : clock_(clock),
      active_(false),
      activeOp_(PhysicalAuthOperation::PHYS_OP_NONE),
      expiresAtMs_(0UL),
      failedAttempts_(0U) {
    memset(challengeCode_, 0, sizeof(challengeCode_));
}

bool PhysicalAuthorizationService::grantPhysicalAuthorization(PhysicalAuthOperation op,
                                                              uint32_t ttlSec) {
    if (op == PhysicalAuthOperation::PHYS_OP_NONE) {
        return false;
    }
    char code[8] = {0};
    if (!CryptoRng::generateChallengeCode(code, sizeof(code))) {
        return false;
    }
    const uint32_t clampedTtl = (ttlSec < 30UL || ttlSec > 600UL)
                                    ? app_config::AUTH_PHYS_CHALLENGE_TTL_SEC
                                    : ttlSec;
    active_         = true;
    activeOp_       = op;
    expiresAtMs_    = clock_.millis() + (clampedTtl * 1000UL);
    failedAttempts_ = 0U;
    memcpy(challengeCode_, code, sizeof(challengeCode_));
    CryptoRng::secureZero(code, sizeof(code));
    return true;
}

void PhysicalAuthorizationService::cancel() {
    active_         = false;
    activeOp_       = PhysicalAuthOperation::PHYS_OP_NONE;
    expiresAtMs_    = 0UL;
    failedAttempts_ = 0U;
    CryptoRng::secureZero(challengeCode_, sizeof(challengeCode_));
}

void PhysicalAuthorizationService::tick() {
    if (active_ && static_cast<int32_t>(clock_.millis() - expiresAtMs_) >= 0) {
        cancel();
    }
}

bool PhysicalAuthorizationService::isActive() const {
    return active_ && static_cast<int32_t>(clock_.millis() - expiresAtMs_) < 0;
}

uint32_t PhysicalAuthorizationService::getRemainingSec() const {
    if (!isActive()) {
        return 0UL;
    }
    const hal::TimeMs rem = expiresAtMs_ - clock_.millis();
    return (rem + 999UL) / 1000UL;
}

bool PhysicalAuthorizationService::getActiveChallengeForGlcd(char* outCode, size_t maxLen) const {
    if (!isActive() || outCode == nullptr || maxLen < 7U) {
        return false;
    }
    strncpy(outCode, challengeCode_, maxLen - 1U);
    outCode[maxLen - 1U] = '\0';
    return true;
}

PhysicalAuthVerifyStatus PhysicalAuthorizationService::consumeAuthorization(
    PhysicalAuthOperation expectedOp, const char* suppliedChallenge) {
    if (!active_) {
        return PhysicalAuthVerifyStatus::PVERIFY_NO_ACTIVE_GRANT;
    }
    if (static_cast<int32_t>(clock_.millis() - expiresAtMs_) >= 0) {
        cancel();
        return PhysicalAuthVerifyStatus::PVERIFY_EXPIRED;
    }
    if (activeOp_ != expectedOp) {
        return PhysicalAuthVerifyStatus::PVERIFY_WRONG_OPERATION;
    }
    if (suppliedChallenge == nullptr ||
        !CryptoRng::constantTimeEqualStr(challengeCode_, suppliedChallenge)) {
        ++failedAttempts_;
        if (failedAttempts_ >= app_config::AUTH_PHYS_MAX_ATTEMPTS) {
            cancel();
            return PhysicalAuthVerifyStatus::PVERIFY_ATTEMPTS_EXCEEDED;
        }
        return PhysicalAuthVerifyStatus::PVERIFY_CODE_MISMATCH;
    }
    // Single-use: immediately invalidate upon successful verification to prevent replay!
    cancel();
    return PhysicalAuthVerifyStatus::PVERIFY_OK;
}

}  // namespace auth
}  // namespace tankview
