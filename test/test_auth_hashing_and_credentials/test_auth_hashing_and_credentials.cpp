#include <string.h>
#include <unity.h>

#include "CredentialStore.h"
#include "MockBoardHal.h"
#include "MockKeyValueStore.h"
#include "PasswordHasher.h"
#include "PasswordPolicy.h"
#include "UserManager.h"

using namespace tankview::auth;
using namespace tankview::hal;
using namespace tankview::storage;

namespace {

void hexToBytes(const char* hex, uint8_t* out, size_t byteLen) {
    for (size_t i = 0U; i < byteLen; ++i) {
        auto nibble = [](char c) -> uint8_t {
            if (c >= '0' && c <= '9') return static_cast<uint8_t>(c - '0');
            if (c >= 'a' && c <= 'f') return static_cast<uint8_t>(10 + (c - 'a'));
            if (c >= 'A' && c <= 'F') return static_cast<uint8_t>(10 + (c - 'A'));
            return 0U;
        };
        out[i] = static_cast<uint8_t>((nibble(hex[i * 2U]) << 4U) | nibble(hex[i * 2U + 1U]));
    }
}

void test_pbkdf2_hmac_sha256_rfc6070_known_answers() {
    uint8_t dk[32]       = {0};
    uint8_t expected[32] = {0};

    // RFC 6070 / IEEE P1363 PBKDF2-HMAC-SHA256 vector 1 (c = 1)
    TEST_ASSERT_TRUE(PasswordHasher::derivePbkdf2Sha256(
        reinterpret_cast<const uint8_t*>("password"), 8U,
        reinterpret_cast<const uint8_t*>("salt"), 4U, 1UL, dk, 32U));
    hexToBytes("120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b", expected, 32U);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, dk, 32U);

    // Vector 2 (c = 2)
    TEST_ASSERT_TRUE(PasswordHasher::derivePbkdf2Sha256(
        reinterpret_cast<const uint8_t*>("password"), 8U,
        reinterpret_cast<const uint8_t*>("salt"), 4U, 2UL, dk, 32U));
    hexToBytes("ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43", expected, 32U);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, dk, 32U);

    // Vector 3 (c = 4096)
    TEST_ASSERT_TRUE(PasswordHasher::derivePbkdf2Sha256(
        reinterpret_cast<const uint8_t*>("password"), 8U,
        reinterpret_cast<const uint8_t*>("salt"), 4U, 4096UL, dk, 32U));
    hexToBytes("c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a", expected, 32U);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, dk, 32U);
}

void test_password_hasher_unique_salts_and_iteration_floor() {
    // Production mode enforces >= 10,000 iteration floor (clamps up to production default 50,000)
    PasswordHasher prodHasher(500UL, false);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(tankview::app_config::AUTH_PBKDF2_MIN_PROD_ITERATIONS,
                                        prodHasher.getDefaultIterations());

    // Fast isolated host-test iteration count
    PasswordHasher hasher(120UL, true);
    PasswordHashRecord r1{};
    PasswordHashRecord r2{};
    const char* pw = "TankView-Pump-Safe-Passphrase-2026!";

    TEST_ASSERT_TRUE(hasher.hashPassword(pw, strlen(pw), r1));
    TEST_ASSERT_TRUE(hasher.hashPassword(pw, strlen(pw), r2));
    TEST_ASSERT_EQUAL_UINT32(120UL, r1.iterations);
    TEST_ASSERT_TRUE(memcmp(r1.salt, r2.salt, sizeof(r1.salt)) != 0);
    TEST_ASSERT_TRUE(memcmp(r1.hash, r2.hash, sizeof(r1.hash)) != 0);

    TEST_ASSERT_TRUE(hasher.verifyPassword(pw, strlen(pw), r1));
    TEST_ASSERT_TRUE(hasher.verifyPassword(pw, strlen(pw), r2));
    TEST_ASSERT_FALSE(hasher.verifyPassword("Wrong-Passphrase-2026!", 22U, r1));
    TEST_ASSERT_FALSE(hasher.needsRehash(r1));

    hasher.setDefaultIterations(240UL, true);
    TEST_ASSERT_TRUE(hasher.needsRehash(r1));
}

void test_password_policy_nist_rules() {
    // Too short (< 15 chars)
    TEST_ASSERT_EQUAL_INT(static_cast<int>(PasswordPolicyError::PWD_TOO_SHORT),
                          static_cast<int>(PasswordPolicy::validate("short123456789", 14U)));

    // Common weak passwords rejected
    TEST_ASSERT_EQUAL_INT(static_cast<int>(PasswordPolicyError::PWD_WEAK_COMMON),
                          static_cast<int>(PasswordPolicy::validate("password1234567", 15U)));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(PasswordPolicyError::PWD_WEAK_COMMON),
                          static_cast<int>(PasswordPolicy::validate("tankview1234567", 15U)));

    // Contains username or deviceId rejected
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(PasswordPolicyError::PWD_CONTAINS_USERNAME),
        static_cast<int>(PasswordPolicy::validate("my-operator-secret-123", 22U, "operator",
                                                  "TV-A1B2C3")));
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(PasswordPolicyError::PWD_CONTAINS_DEVICE_ID),
        static_cast<int>(PasswordPolicy::validate("secret-TV-A1B2C3-pass", 21U, "admin",
                                                  "TV-A1B2C3")));

    // 64-char passphrase accepted without truncation; 65-char rejected
    const char* p64 = "correct horse battery staple reservoir pump controller safety 26";
    TEST_ASSERT_EQUAL_UINT32(64U, static_cast<uint32_t>(strlen(p64)));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(PasswordPolicyError::PWD_OK),
                          static_cast<int>(PasswordPolicy::validate(p64, 64U, "admin", "TV-0001")));
    const char* p65 = "correct horse battery staple reservoir pump controller safety 26!";
    TEST_ASSERT_EQUAL_INT(static_cast<int>(PasswordPolicyError::PWD_TOO_LONG),
                          static_cast<int>(PasswordPolicy::validate(p65, 65U)));
}

void test_credential_store_dual_slot_corruption_and_service_reboot_expiry() {
    MockKeyValueStore kv;
    kv.init();
    MockClock clock;
    clock.setMillis(1000UL);
    CredentialStore store(kv);
    UserManager users(store, clock);
    PasswordHasher hasher(80UL, true);

    // 1. Virgin state is strictly UNINITIALIZED
    CredentialLoadReport rep = users.loadFromStorage();
    TEST_ASSERT_EQUAL_INT(static_cast<int>(CredentialStoreState::CSTORE_UNINITIALIZED),
                          static_cast<int>(rep.state));
    TEST_ASSERT_TRUE(users.isUninitialized());
    TEST_ASSERT_FALSE(users.isCorrupted());

    // 2. Create initial admin + temporary SERVICE_TECHNICIAN account
    const char* adminPw = "Blue-Reservoir-Admin-Key-2026";
    PasswordHashRecord hAdmin{};
    TEST_ASSERT_TRUE(hasher.hashPassword(adminPw, strlen(adminPw), hAdmin));
    uint32_t adminId = 0UL;
    TEST_ASSERT_EQUAL_INT(static_cast<int>(UserOpStatus::UOP_OK),
                          static_cast<int>(users.createInitialAdmin("owner", "Owner", hAdmin, 1UL,
                                                                    0ULL, adminId)));

    // Verify plaintext password does NOT exist anywhere in raw NVS blobs!
    uint8_t rawBlob[1408] = {0};
    size_t rawLen         = 0U;
    TEST_ASSERT_EQUAL_INT(static_cast<int>(StorageResult::SUCCESS),
                          static_cast<int>(kv.getBytes(CredentialStore::kKvNamespace,
                                                       CredentialStore::kKeySlotA, rawBlob,
                                                       sizeof(rawBlob), rawLen)));
    TEST_ASSERT_GREATER_THAN_UINT32(32U, static_cast<uint32_t>(rawLen));
    bool foundPlaintext = false;
    for (size_t i = 0U; i + strlen(adminPw) <= rawLen; ++i) {
        if (memcmp(rawBlob + i, adminPw, strlen(adminPw)) == 0) {
            foundPlaintext = true;
        }
    }
    TEST_ASSERT_FALSE(foundPlaintext);

    // Add temporary SERVICE_TECHNICIAN grant (also populates slot B!)
    PasswordHashRecord hSvc{};
    TEST_ASSERT_TRUE(hasher.hashPassword("Temp-Service-Tech-Grant-2026!", 29U, hSvc));
    uint32_t svcId = 0UL;
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(UserOpStatus::UOP_OK),
        static_cast<int>(users.createUser("tech1", "Field Tech", UserRole::UROLE_SERVICE_TECHNICIAN,
                                          hSvc, 1UL, 0ULL, 1800UL, svcId)));

    // 3. Corrupt slot B -> reboot recovers cleanly from slot A!
    uint8_t garbage[64];
    memset(garbage, 0xFF, sizeof(garbage));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(StorageResult::SUCCESS),
                          static_cast<int>(kv.putBytes(CredentialStore::kKvNamespace,
                                                       CredentialStore::kKeySlotB, garbage,
                                                       sizeof(garbage))));
    UserManager rebootedUsers(store, clock);
    rep = rebootedUsers.loadFromStorage();
    TEST_ASSERT_EQUAL_INT(static_cast<int>(CredentialStoreState::CSTORE_VALID),
                          static_cast<int>(rep.state));
    TEST_ASSERT_TRUE(rebootedUsers.isInitialSetupCompleted());

    // 4. Reload with both slots valid -> SERVICE_TECHNICIAN grant auto-expired on reboot!
    UserManager rebooted2(store, clock);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(UserOpStatus::UOP_OK),
        static_cast<int>(users.createUser("tech2", "Temp Tech", UserRole::UROLE_SERVICE_TECHNICIAN,
                                          hSvc, 1UL, 0ULL, 600UL, svcId)));
    rep = rebooted2.loadFromStorage();
    TEST_ASSERT_EQUAL_INT(static_cast<int>(CredentialStoreState::CSTORE_VALID),
                          static_cast<int>(rep.state));
    const UserRecord* loadedTech = rebooted2.findByUsername("tech2");
    TEST_ASSERT_NOT_NULL(loadedTech);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(AccountStatus::ACCT_EXPIRED),
                          static_cast<int>(loadedTech->status));

    // 5. Corrupt BOTH slots -> MUST report CSTORE_CORRUPTED & NEVER reopen unrestricted setup!
    TEST_ASSERT_EQUAL_INT(static_cast<int>(StorageResult::SUCCESS),
                          static_cast<int>(kv.putBytes(CredentialStore::kKvNamespace,
                                                       CredentialStore::kKeySlotA, garbage,
                                                       sizeof(garbage))));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(StorageResult::SUCCESS),
                          static_cast<int>(kv.putBytes(CredentialStore::kKvNamespace,
                                                       CredentialStore::kKeySlotB, garbage,
                                                       sizeof(garbage))));
    UserManager corruptedUsers(store, clock);
    rep = corruptedUsers.loadFromStorage();
    TEST_ASSERT_EQUAL_INT(static_cast<int>(CredentialStoreState::CSTORE_CORRUPTED),
                          static_cast<int>(rep.state));
    TEST_ASSERT_TRUE(corruptedUsers.isCorrupted());
    TEST_ASSERT_FALSE(corruptedUsers.isUninitialized());
    uint32_t dummyId = 0UL;
    TEST_ASSERT_EQUAL_INT(static_cast<int>(UserOpStatus::UOP_CORRUPTED_STORAGE),
                          static_cast<int>(corruptedUsers.createInitialAdmin(
                              "attacker", "Attacker", hAdmin, 2UL, 0ULL, dummyId)));
}

}  // namespace

void setUp() {}
void tearDown() {}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_pbkdf2_hmac_sha256_rfc6070_known_answers);
    RUN_TEST(test_password_hasher_unique_salts_and_iteration_floor);
    RUN_TEST(test_password_policy_nist_rules);
    RUN_TEST(test_credential_store_dual_slot_corruption_and_service_reboot_expiry);
    return UNITY_END();
}
