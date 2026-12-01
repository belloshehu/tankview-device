#ifndef TANKVIEW_PASSWORD_POLICY_H
#define TANKVIEW_PASSWORD_POLICY_H

#include <stddef.h>
#include <stdint.h>

#include "app_config.h"

namespace tankview {
namespace auth {

enum class PasswordPolicyError : uint8_t {
    PWD_OK = 0,
    PWD_TOO_SHORT,
    PWD_TOO_LONG,
    PWD_INVALID_CHAR,
    PWD_WEAK_COMMON,
    PWD_CONTAINS_DEVICE_ID,
    PWD_CONTAINS_USERNAME
};

inline const char* passwordPolicyErrorToStr(PasswordPolicyError e) {
    switch (e) {
        case PasswordPolicyError::PWD_OK:
            return "OK";
        case PasswordPolicyError::PWD_TOO_SHORT:
            return "PASSWORD_TOO_SHORT";
        case PasswordPolicyError::PWD_TOO_LONG:
            return "PASSWORD_TOO_LONG";
        case PasswordPolicyError::PWD_INVALID_CHAR:
            return "PASSWORD_INVALID_CHAR";
        case PasswordPolicyError::PWD_WEAK_COMMON:
            return "PASSWORD_TOO_COMMON";
        case PasswordPolicyError::PWD_CONTAINS_DEVICE_ID:
            return "PASSWORD_CONTAINS_DEVICE_ID";
        case PasswordPolicyError::PWD_CONTAINS_USERNAME:
            return "PASSWORD_CONTAINS_USERNAME";
        default:
            return "PASSWORD_INVALID";
    }
}

struct PasswordPolicyConfig {
    size_t minLength;
    size_t maxLength;

    static PasswordPolicyConfig createDefault() {
        return {app_config::AUTH_MIN_PASSWORD_LEN, app_config::AUTH_MAX_PASSWORD_LEN};
    }
};

// NIST SP 800-63B aligned password policy (Phase 10 Section 8):
// - Minimum 15 characters, supports passphrases up to 64 characters (never truncates!).
// - No arbitrary mandatory character-composition rules.
// - Rejects common weak/default passwords, device IDs, and usernames.
class PasswordPolicy {
public:
    static PasswordPolicyError validate(const char* password, size_t len,
                                        const char* username = nullptr,
                                        const char* deviceId = nullptr,
                                        const PasswordPolicyConfig& cfg =
                                            PasswordPolicyConfig::createDefault());

    static bool validateUsername(const char* username);
};

}  // namespace auth
}  // namespace tankview

#endif  // TANKVIEW_PASSWORD_POLICY_H
