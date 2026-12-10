#include "UserManager.h"

#include <ctype.h>
#include <string.h>

#include "CryptoRng.h"
#include "PasswordPolicy.h"

namespace tankview {
namespace auth {

UserManager::UserManager(CredentialStore& store, const hal::IClock& clock)
    : store_(store), clock_(clock), reg_{} {
    reg_.schemaVersion = CredentialStore::kSchemaVer;
    reg_.nextUserId    = 1UL;
}

CredentialLoadReport UserManager::loadFromStorage() { return store_.load(reg_); }

bool UserManager::usernameEqualsIgnoreCase(const char* a, const char* b) {
    if (a == nullptr || b == nullptr) {
        return false;
    }
    while (*a != '\0' && *b != '\0') {
        if (tolower(static_cast<unsigned char>(*a)) != tolower(static_cast<unsigned char>(*b))) {
            return false;
        }
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

UserRecord* UserManager::findMutableById(uint32_t userId) {
    for (size_t i = 0U; i < app_config::AUTH_MAX_USERS; ++i) {
        if (reg_.users[i].inUse && reg_.users[i].userId == userId) {
            return &reg_.users[i];
        }
    }
    return nullptr;
}

const UserRecord* UserManager::findById(uint32_t userId) const {
    for (size_t i = 0U; i < app_config::AUTH_MAX_USERS; ++i) {
        if (reg_.users[i].inUse && reg_.users[i].userId == userId) {
            return &reg_.users[i];
        }
    }
    return nullptr;
}

const UserRecord* UserManager::findByUsername(const char* username) const {
    if (username == nullptr) {
        return nullptr;
    }
    for (size_t i = 0U; i < app_config::AUTH_MAX_USERS; ++i) {
        if (reg_.users[i].inUse && usernameEqualsIgnoreCase(reg_.users[i].username, username)) {
            return &reg_.users[i];
        }
    }
    return nullptr;
}

const UserRecord* UserManager::getAtSlot(size_t idx) const {
    if (idx >= app_config::AUTH_MAX_USERS || !reg_.users[idx].inUse) {
        return nullptr;
    }
    return &reg_.users[idx];
}

size_t UserManager::getUserCount() const {
    size_t n = 0U;
    for (size_t i = 0U; i < app_config::AUTH_MAX_USERS; ++i) {
        if (reg_.users[i].inUse) {
            ++n;
        }
    }
    return n;
}

size_t UserManager::getActiveAdminCount() const {
    size_t n = 0U;
    for (size_t i = 0U; i < app_config::AUTH_MAX_USERS; ++i) {
        if (reg_.users[i].inUse && reg_.users[i].role == UserRole::UROLE_ADMINISTRATOR &&
            reg_.users[i].status == AccountStatus::ACCT_ACTIVE) {
            ++n;
        }
    }
    return n;
}

UserOpStatus UserManager::createInitialAdmin(const char* username, const char* displayName,
                                             const PasswordHashRecord& hash, uint32_t bootId,
                                             uint64_t epochSec, uint32_t& outUserId) {
    if (isCorrupted()) {
        return UserOpStatus::UOP_CORRUPTED_STORAGE;
    }
    if (reg_.initialSetupCompleted || getActiveAdminCount() > 0U) {
        return UserOpStatus::UOP_DUPLICATE_USERNAME;
    }
    if (!PasswordPolicy::validateUsername(username)) {
        return UserOpStatus::UOP_INVALID_USERNAME;
    }

    CredentialRegistry backup = reg_;
    memset(&reg_, 0, sizeof(reg_));
    reg_.schemaVersion         = CredentialStore::kSchemaVer;
    reg_.sequenceNumber        = backup.sequenceNumber;
    reg_.initialSetupCompleted = true;
    reg_.nextUserId            = 2UL;
    reg_.userCount             = 1U;

    UserRecord& u          = reg_.users[0];
    u.inUse                = true;
    u.userId               = 1UL;
    strncpy(u.username, username, sizeof(u.username) - 1U);
    strncpy(u.displayName,
            (displayName != nullptr && displayName[0] != '\0') ? displayName : username,
            sizeof(u.displayName) - 1U);
    u.role                 = UserRole::UROLE_ADMINISTRATOR;
    u.status               = AccountStatus::ACCT_ACTIVE;
    u.passwordHash         = hash;
    u.credentialRevision   = 1UL;
    u.createdEpochSec      = epochSec;
    u.createdBootId        = bootId;
    u.lastPasswordChangeMs = clock_.millis();

    if (store_.save(reg_) != storage::StorageResult::SUCCESS) {
        reg_ = backup;
        return UserOpStatus::UOP_STORAGE_ERROR;
    }
    outUserId = u.userId;
    return UserOpStatus::UOP_OK;
}

UserOpStatus UserManager::resetPrimaryAdminPasswordForRecovery(const char* newUsernameIfCorrupted,
                                                               const PasswordHashRecord& newHash,
                                                               uint32_t bootId, uint64_t epochSec,
                                                               uint32_t& outAdminUserId) {
    CredentialRegistry backup = reg_;

    // If storage was corrupted, rebuild cleanly with a single recovered administrator!
    if (isCorrupted() || getActiveAdminCount() == 0U) {
        const char* uname = (newUsernameIfCorrupted != nullptr &&
                             PasswordPolicy::validateUsername(newUsernameIfCorrupted))
                                ? newUsernameIfCorrupted
                                : "admin";
        store_.eraseForAuthorizedRecovery();
        memset(&reg_, 0, sizeof(reg_));
        reg_.schemaVersion         = CredentialStore::kSchemaVer;
        reg_.initialSetupCompleted = true;
        reg_.nextUserId            = 2UL;
        reg_.userCount             = 1U;

        UserRecord& u          = reg_.users[0];
        u.inUse                = true;
        u.userId               = 1UL;
        strncpy(u.username, uname, sizeof(u.username) - 1U);
        strncpy(u.displayName, "Administrator", sizeof(u.displayName) - 1U);
        u.role                 = UserRole::UROLE_ADMINISTRATOR;
        u.status               = AccountStatus::ACCT_ACTIVE;
        u.passwordHash         = newHash;
        u.credentialRevision   = 1UL;
        u.createdEpochSec      = epochSec;
        u.createdBootId        = bootId;
        u.lastPasswordChangeMs = clock_.millis();

        if (store_.save(reg_) != storage::StorageResult::SUCCESS) {
            reg_ = backup;
            return UserOpStatus::UOP_STORAGE_ERROR;
        }
        outAdminUserId = u.userId;
        return UserOpStatus::UOP_OK;
    }

    // Update first active administrator's password & bump credentialRevision
    for (size_t i = 0U; i < app_config::AUTH_MAX_USERS; ++i) {
        if (reg_.users[i].inUse && reg_.users[i].role == UserRole::UROLE_ADMINISTRATOR) {
            reg_.users[i].status               = AccountStatus::ACCT_ACTIVE;
            reg_.users[i].passwordHash         = newHash;
            reg_.users[i].lastPasswordChangeMs = clock_.millis();
            ++reg_.users[i].credentialRevision;
            if (store_.save(reg_) != storage::StorageResult::SUCCESS) {
                reg_ = backup;
                return UserOpStatus::UOP_STORAGE_ERROR;
            }
            outAdminUserId = reg_.users[i].userId;
            return UserOpStatus::UOP_OK;
        }
    }
    return UserOpStatus::UOP_USER_NOT_FOUND;
}

UserOpStatus UserManager::createUser(const char* username, const char* displayName, UserRole role,
                                     const PasswordHashRecord& hash, uint32_t bootId,
                                     uint64_t epochSec, uint32_t serviceGrantTtlSec,
                                     uint32_t& outUserId) {
    if (!PasswordPolicy::validateUsername(username) || role == UserRole::UROLE_NONE) {
        return UserOpStatus::UOP_INVALID_USERNAME;
    }
    if (findByUsername(username) != nullptr) {
        return UserOpStatus::UOP_DUPLICATE_USERNAME;
    }
    size_t freeIdx = app_config::AUTH_MAX_USERS;
    for (size_t i = 0U; i < app_config::AUTH_MAX_USERS; ++i) {
        if (!reg_.users[i].inUse) {
            freeIdx = i;
            break;
        }
    }
    if (freeIdx >= app_config::AUTH_MAX_USERS) {
        return UserOpStatus::UOP_USER_LIMIT_REACHED;
    }

    CredentialRegistry backup = reg_;
    UserRecord& u             = reg_.users[freeIdx];
    memset(&u, 0, sizeof(u));
    u.inUse                = true;
    u.userId               = reg_.nextUserId++;
    strncpy(u.username, username, sizeof(u.username) - 1U);
    strncpy(u.displayName,
            (displayName != nullptr && displayName[0] != '\0') ? displayName : username,
            sizeof(u.displayName) - 1U);
    u.role                 = role;
    u.status               = AccountStatus::ACCT_ACTIVE;
    u.passwordHash         = hash;
    u.credentialRevision   = 1UL;
    u.createdEpochSec      = epochSec;
    u.createdBootId        = bootId;
    u.lastPasswordChangeMs = clock_.millis();

    if (role == UserRole::UROLE_SERVICE_TECHNICIAN) {
        const uint32_t ttlSec = (serviceGrantTtlSec == 0UL || serviceGrantTtlSec > 86400UL)
                                    ? 3600UL
                                    : serviceGrantTtlSec;
        u.expiresMonoMs      = clock_.millis() + (ttlSec * 1000UL);
        u.expiresEpochSec    = (epochSec > 0ULL) ? (epochSec + ttlSec) : 0ULL;
        u.invalidateOnReboot = (epochSec == 0ULL);  // Invalidate on reboot when wall clock unsynced!
    }

    reg_.userCount = static_cast<uint8_t>(getUserCount());
    if (store_.save(reg_) != storage::StorageResult::SUCCESS) {
        reg_ = backup;
        return UserOpStatus::UOP_STORAGE_ERROR;
    }
    outUserId = u.userId;
    return UserOpStatus::UOP_OK;
}

UserOpStatus UserManager::updateUsername(uint32_t userId, const char* newUsername) {
    if (newUsername == nullptr || !PasswordPolicy::validateUsername(newUsername)) {
        return UserOpStatus::UOP_INVALID_USERNAME;
    }
    UserRecord* u = findMutableById(userId);
    if (u == nullptr) {
        return UserOpStatus::UOP_USER_NOT_FOUND;
    }
    for (size_t i = 0U; i < app_config::AUTH_MAX_USERS; ++i) {
        if (reg_.users[i].inUse && reg_.users[i].userId != userId &&
            usernameEqualsIgnoreCase(reg_.users[i].username, newUsername)) {
            return UserOpStatus::UOP_DUPLICATE_USERNAME;
        }
    }
    CredentialRegistry backup = reg_;
    memset(u->username, 0, sizeof(u->username));
    strncpy(u->username, newUsername, sizeof(u->username) - 1U);
    ++u->credentialRevision;
    if (store_.save(reg_) != storage::StorageResult::SUCCESS) {
        reg_ = backup;
        return UserOpStatus::UOP_STORAGE_ERROR;
    }
    return UserOpStatus::UOP_OK;
}

UserOpStatus UserManager::updateDisplayName(uint32_t userId, const char* displayName) {
    UserRecord* u = findMutableById(userId);
    if (u == nullptr) {
        return UserOpStatus::UOP_USER_NOT_FOUND;
    }
    CredentialRegistry backup = reg_;
    memset(u->displayName, 0, sizeof(u->displayName));
    if (displayName != nullptr) {
        strncpy(u->displayName, displayName, sizeof(u->displayName) - 1U);
    }
    if (store_.save(reg_) != storage::StorageResult::SUCCESS) {
        reg_ = backup;
        return UserOpStatus::UOP_STORAGE_ERROR;
    }
    return UserOpStatus::UOP_OK;
}

UserOpStatus UserManager::setAccountStatus(uint32_t userId, AccountStatus newStatus) {
    UserRecord* u = findMutableById(userId);
    if (u == nullptr) {
        return UserOpStatus::UOP_USER_NOT_FOUND;
    }
    if (u->role == UserRole::UROLE_ADMINISTRATOR && u->status == AccountStatus::ACCT_ACTIVE &&
        newStatus != AccountStatus::ACCT_ACTIVE && getActiveAdminCount() <= 1U) {
        return UserOpStatus::UOP_LAST_ADMIN_PROTECTED;
    }
    CredentialRegistry backup = reg_;
    u->status                 = newStatus;
    ++u->credentialRevision;
    if (store_.save(reg_) != storage::StorageResult::SUCCESS) {
        reg_ = backup;
        return UserOpStatus::UOP_STORAGE_ERROR;
    }
    return UserOpStatus::UOP_OK;
}

UserOpStatus UserManager::changeRole(uint32_t userId, UserRole newRole) {
    if (newRole == UserRole::UROLE_NONE) {
        return UserOpStatus::UOP_INVALID_USERNAME;
    }
    UserRecord* u = findMutableById(userId);
    if (u == nullptr) {
        return UserOpStatus::UOP_USER_NOT_FOUND;
    }
    if (u->role == UserRole::UROLE_ADMINISTRATOR && newRole != UserRole::UROLE_ADMINISTRATOR &&
        u->status == AccountStatus::ACCT_ACTIVE && getActiveAdminCount() <= 1U) {
        return UserOpStatus::UOP_LAST_ADMIN_PROTECTED;
    }
    CredentialRegistry backup = reg_;
    u->role                   = newRole;
    ++u->credentialRevision;
    if (store_.save(reg_) != storage::StorageResult::SUCCESS) {
        reg_ = backup;
        return UserOpStatus::UOP_STORAGE_ERROR;
    }
    return UserOpStatus::UOP_OK;
}

UserOpStatus UserManager::updatePasswordHash(uint32_t userId, const PasswordHashRecord& newHash) {
    UserRecord* u = findMutableById(userId);
    if (u == nullptr) {
        return UserOpStatus::UOP_USER_NOT_FOUND;
    }
    CredentialRegistry backup = reg_;
    u->passwordHash           = newHash;
    u->lastPasswordChangeMs   = clock_.millis();
    ++u->credentialRevision;
    if (store_.save(reg_) != storage::StorageResult::SUCCESS) {
        reg_ = backup;
        return UserOpStatus::UOP_STORAGE_ERROR;
    }
    return UserOpStatus::UOP_OK;
}

UserOpStatus UserManager::deleteUser(uint32_t userId) {
    UserRecord* u = findMutableById(userId);
    if (u == nullptr) {
        return UserOpStatus::UOP_USER_NOT_FOUND;
    }
    if (u->role == UserRole::UROLE_ADMINISTRATOR && u->status == AccountStatus::ACCT_ACTIVE &&
        getActiveAdminCount() <= 1U) {
        return UserOpStatus::UOP_LAST_ADMIN_PROTECTED;
    }
    CredentialRegistry backup = reg_;
    CryptoRng::secureZero(u, sizeof(*u));
    reg_.userCount = static_cast<uint8_t>(getUserCount());
    if (store_.save(reg_) != storage::StorageResult::SUCCESS) {
        reg_ = backup;
        return UserOpStatus::UOP_STORAGE_ERROR;
    }
    return UserOpStatus::UOP_OK;
}

void UserManager::refreshAccountExpirations(uint64_t currentEpochSec) {
    const hal::TimeMs nowMs = clock_.millis();
    for (size_t i = 0U; i < app_config::AUTH_MAX_USERS; ++i) {
        UserRecord& u = reg_.users[i];
        if (!u.inUse || u.status != AccountStatus::ACCT_ACTIVE) {
            continue;
        }
        bool expired = false;
        if (u.expiresMonoMs != 0UL && static_cast<int32_t>(nowMs - u.expiresMonoMs) >= 0) {
            expired = true;
        }
        if (u.expiresEpochSec > 0ULL && currentEpochSec > 0ULL &&
            currentEpochSec >= u.expiresEpochSec) {
            expired = true;
        }
        if (expired) {
            u.status = AccountStatus::ACCT_EXPIRED;
            ++u.credentialRevision;
        }
    }
}

}  // namespace auth
}  // namespace tankview
