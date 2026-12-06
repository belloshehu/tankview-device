#ifndef TANKVIEW_USER_MANAGER_H
#define TANKVIEW_USER_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#include "CredentialStore.h"
#include "HalInterfaces.h"
#include "UserTypes.h"

namespace tankview {
namespace auth {

enum class UserOpStatus : uint8_t {
    UOP_OK = 0,
    UOP_INVALID_USERNAME,
    UOP_DUPLICATE_USERNAME,
    UOP_USER_NOT_FOUND,
    UOP_USER_LIMIT_REACHED,
    UOP_LAST_ADMIN_PROTECTED,
    UOP_STORAGE_ERROR,
    UOP_CORRUPTED_STORAGE
};

// Bounded local user account registry (<= 8 users, Phase 10 Section 6 & 12).
// - Protects the last active ADMINISTRATOR from deletion, disabling, or demotion.
// - Enforces within-boot monotonic expiry for temporary SERVICE_TECHNICIAN grants.
class UserManager {
public:
    UserManager(CredentialStore& store, const hal::IClock& clock);

    CredentialLoadReport loadFromStorage();

    bool isInitialSetupCompleted() const { return reg_.initialSetupCompleted; }
    bool isCorrupted() const { return store_.getLastState() == CredentialStoreState::CSTORE_CORRUPTED; }
    bool isUninitialized() const {
        return store_.getLastState() == CredentialStoreState::CSTORE_UNINITIALIZED &&
               !reg_.initialSetupCompleted;
    }

    // Complete first-time administrator setup transactionally (fails if already set up or corrupted)
    UserOpStatus createInitialAdmin(const char* username, const char* displayName,
                                    const PasswordHashRecord& hash, uint32_t bootId,
                                    uint64_t epochSec, uint32_t& outUserId);

    // Authorized recovery reset of administrator credentials (preserves other operational stores!)
    UserOpStatus resetPrimaryAdminPasswordForRecovery(const char* newUsernameIfCorrupted,
                                                      const PasswordHashRecord& newHash,
                                                      uint32_t bootId, uint64_t epochSec,
                                                      uint32_t& outAdminUserId);

    UserOpStatus createUser(const char* username, const char* displayName, UserRole role,
                            const PasswordHashRecord& hash, uint32_t bootId, uint64_t epochSec,
                            uint32_t serviceGrantTtlSec, uint32_t& outUserId);
    UserOpStatus updateUsername(uint32_t userId, const char* newUsername);
    UserOpStatus updateDisplayName(uint32_t userId, const char* displayName);
    UserOpStatus setAccountStatus(uint32_t userId, AccountStatus newStatus);
    UserOpStatus changeRole(uint32_t userId, UserRole newRole);
    UserOpStatus updatePasswordHash(uint32_t userId, const PasswordHashRecord& newHash);
    UserOpStatus deleteUser(uint32_t userId);

    // Check monotonic / wall-clock expiry on SERVICE_TECHNICIAN accounts
    void refreshAccountExpirations(uint64_t currentEpochSec = 0ULL);

    const UserRecord* findById(uint32_t userId) const;
    const UserRecord* findByUsername(const char* username) const;
    const UserRecord* getAtSlot(size_t idx) const;

    size_t getUserCount() const;
    size_t getActiveAdminCount() const;
    const CredentialRegistry& getRegistry() const { return reg_; }

private:
    UserRecord* findMutableById(uint32_t userId);
    static bool usernameEqualsIgnoreCase(const char* a, const char* b);

    CredentialStore&   store_;
    const hal::IClock& clock_;
    CredentialRegistry reg_;
};

}  // namespace auth
}  // namespace tankview

#endif  // TANKVIEW_USER_MANAGER_H
