#ifndef TANKVIEW_USER_TYPES_H
#define TANKVIEW_USER_TYPES_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "HalTypes.h"
#include "PasswordHasher.h"
#include "app_config.h"

namespace tankview {
namespace auth {

enum class UserRole : uint8_t {
    UROLE_NONE = 0,
    UROLE_VIEWER,
    UROLE_OPERATOR,
    UROLE_ADMINISTRATOR,
    UROLE_SERVICE_TECHNICIAN
};

inline const char* userRoleToStr(UserRole r) {
    switch (r) {
        case UserRole::UROLE_VIEWER:
            return "VIEWER";
        case UserRole::UROLE_OPERATOR:
            return "OPERATOR";
        case UserRole::UROLE_ADMINISTRATOR:
            return "ADMINISTRATOR";
        case UserRole::UROLE_SERVICE_TECHNICIAN:
            return "SERVICE_TECHNICIAN";
        case UserRole::UROLE_NONE:
        default:
            return "NONE";
    }
}

inline bool parseUserRole(const char* s, UserRole& outRole) {
    if (s == nullptr) {
        return false;
    }
    if (strcmp(s, "VIEWER") == 0) {
        outRole = UserRole::UROLE_VIEWER;
        return true;
    }
    if (strcmp(s, "OPERATOR") == 0) {
        outRole = UserRole::UROLE_OPERATOR;
        return true;
    }
    if (strcmp(s, "ADMINISTRATOR") == 0) {
        outRole = UserRole::UROLE_ADMINISTRATOR;
        return true;
    }
    if (strcmp(s, "SERVICE_TECHNICIAN") == 0) {
        outRole = UserRole::UROLE_SERVICE_TECHNICIAN;
        return true;
    }
    return false;
}

enum class AccountStatus : uint8_t {
    ACCT_ACTIVE = 0,
    ACCT_DISABLED,
    ACCT_EXPIRED
};

inline const char* accountStatusToStr(AccountStatus st) {
    switch (st) {
        case AccountStatus::ACCT_ACTIVE:
            return "ACTIVE";
        case AccountStatus::ACCT_DISABLED:
            return "DISABLED";
        case AccountStatus::ACCT_EXPIRED:
            return "EXPIRED";
        default:
            return "UNKNOWN";
    }
}

struct UserRecord {
    bool               inUse;
    uint32_t           userId;
    char               username[24];
    char               displayName[32];
    UserRole           role;
    AccountStatus      status;
    PasswordHashRecord passwordHash;
    uint32_t           credentialRevision;
    uint64_t           createdEpochSec;         // 0 when created offline
    uint32_t           createdBootId;
    hal::TimeMs        lastPasswordChangeMs;
    uint64_t           expiresEpochSec;         // 0 = no wall-clock expiry
    hal::TimeMs        expiresMonoMs;           // 0 = no within-boot monotonic expiry
    bool               invalidateOnReboot;      // true for within-boot SERVICE_TECHNICIAN grants
};

struct CredentialRegistry {
    uint16_t   schemaVersion;
    uint32_t   sequenceNumber;
    bool       initialSetupCompleted;
    uint32_t   nextUserId;
    uint8_t    userCount;
    UserRecord users[app_config::AUTH_MAX_USERS];
};

}  // namespace auth
}  // namespace tankview

#endif  // TANKVIEW_USER_TYPES_H
