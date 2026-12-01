#include <string.h>
#include <unity.h>

#include "AuthenticationManager.h"
#include "BleSecurityManager.h"
#include "MockBoardHal.h"
#include "MockKeyValueStore.h"

using namespace tankview;
using namespace tankview::auth;
using namespace tankview::ble;
using namespace tankview::hal;

void setUp(void) {}
void tearDown(void) {}

namespace {

struct AuthHarness {
    MockClock                    clk;
    storage::MockKeyValueStore   kv;
    CredentialStore              credStore;
    PasswordHasher               hasher;
    UserManager                  users;
    SessionManager               sessions;
    LoginRateLimiter             rateLim;
    PhysicalAuthorizationService physAuth;
    SecurityAuditService         audit;
    TransportSecurityManager     tls;
    AuthenticationManager        authMgr;

    AuthHarness()
        : credStore(kv),
          hasher(1000U, true),  // Fast test iterations (prod uses 50,000)
          users(credStore, clk),
          sessions(clk, users),
          rateLim(clk),
          physAuth(clk),
          audit(clk),
          tls(&kv, true),
          authMgr(clk, hasher, users, sessions, rateLim, physAuth, audit, tls) {
        clk.setMillis(5000UL);
        kv.init();
        authMgr.init("TV-TEST01");
        authMgr.setRequirePhysicalAuthForSetup(false);
        (void)authMgr.completeInitialSetup("admin", "Admin User", "Cobalt-Reservoir-Key-2026!",
                                           nullptr, "127.0.0.1",
                                           SessionAuthMethod::SESS_BEARER_API);
        const AuthOutcome adminLogin = authMgr.authenticateCredentials(
            "admin", "Cobalt-Reservoir-Key-2026!", SessionAuthMethod::SESS_BEARER_API, "127.0.0.1");
        (void)authMgr.createUserAccount(adminLogin.userId, "viewer1", "Viewer One",
                                        UserRole::UROLE_VIEWER, "Silver-Cistern-Pass-2026!", 0UL);
        (void)authMgr.createUserAccount(adminLogin.userId, "oper1", "Operator One",
                                        UserRole::UROLE_OPERATOR, "Copper-Pump-Access-2026!", 0UL);
        authMgr.logoutSession(adminLogin.sessionId, "test");
    }
};

}  // namespace

void test_ble_security_enforces_physical_pairing_lesc_and_rbac_separation() {
    AuthHarness        h;
    BleSecurityManager sec(h.clk, &h.authMgr, &h.physAuth, &h.audit);

    const uint8_t peer1[6] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x01};
    sec.onClientConnected(1U, peer1);

    // 1. Unencrypted link rejected for challenge and access
    uint8_t      nonce[16];
    BleErrorCode err = BleErrorCode::ERR_OK;
    TEST_ASSERT_FALSE(sec.generateChallenge(1U, nonce, err));
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_LINK_NOT_ENCRYPTED, err);
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_LINK_NOT_ENCRYPTED,
                      sec.checkAccess(1U, Permission::PERM_PUMP_START));

    // 2. Non-LE-Secure-Connections (Just Works / unauthenticated) link rejected
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_LINK_NOT_ENCRYPTED,
                      sec.onLinkEncrypted(1U, peer1, 0U, false, true));

    // 3. Pairing outside physical authorization window rejected
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_PAIRING_CLOSED,
                      sec.onLinkEncrypted(1U, peer1, 0U, true, true));

    // 4. Open physical GLCD pairing window -> 6-digit passkey generated -> LESC bond succeeds & closes window
    TEST_ASSERT_TRUE(sec.openPairingWindow(120UL));
    TEST_ASSERT_TRUE(sec.isPairingWindowOpen());
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(100000UL, sec.getCurrentPasskey());
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(999999UL, sec.getCurrentPasskey());
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_OK, sec.onLinkEncrypted(1U, peer1, 0U, true, true, "Phone1"));
    TEST_ASSERT_FALSE(sec.isPairingWindowOpen());
    TEST_ASSERT_EQUAL_UINT8(1U, sec.getBondCount());

    // 5. Bonded device does NOT automatically receive privileges before app-level login!
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_UNAUTHENTICATED,
                      sec.checkAccess(1U, Permission::PERM_PUMP_READ));

    // 6. VIEWER login succeeds, allows read, rejects pump start & Wi-Fi config
    BleSessionState sess{};
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_OK,
                      sec.authenticateUser(1U, "viewer1", "Silver-Cistern-Pass-2026!", sess));
    TEST_ASSERT_EQUAL(UserRole::UROLE_VIEWER, sess.role);
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_OK, sec.checkAccess(1U, Permission::PERM_PUMP_READ));
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_UNAUTHORIZED,
                      sec.checkAccess(1U, Permission::PERM_PUMP_START));
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_UNAUTHORIZED,
                      sec.checkAccess(1U, Permission::PERM_NETWORK_CONFIGURE));

    // 7. Monotonic offline expiry invalidates session cleanly without NTP
    h.clk.advanceMs(app_config::BLE_SESSION_TTL_MS + 100UL);
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_SESSION_EXPIRED,
                      sec.checkAccess(1U, Permission::PERM_PUMP_READ));
    sec.tick();
    TEST_ASSERT_FALSE(sec.isSessionAuthenticated(1U));
}

void test_ble_bond_storage_full_no_silent_overwrite_and_revocation() {
    AuthHarness        h;
    BleSecurityManager sec(h.clk, &h.authMgr, &h.physAuth, &h.audit);

    for (uint8_t i = 0U; i < app_config::BLE_MAX_BONDS; ++i) {
        const uint8_t peer[6] = {0xAA, 0xBB, 0xCC, 0x00, 0x01, i};
        sec.onClientConnected(i + 1U, peer);
        TEST_ASSERT_TRUE(sec.openPairingWindow(60UL));
        TEST_ASSERT_EQUAL(BleErrorCode::ERR_OK, sec.onLinkEncrypted(i + 1U, peer, 0U, true, true));
        sec.onClientDisconnected(i + 1U);
    }
    TEST_ASSERT_EQUAL_UINT8(app_config::BLE_MAX_BONDS, sec.getBondCount());

    // 5th peer MUST fail with ERR_BOND_STORAGE_FULL (never silently evicting existing bond!)
    const uint8_t peer5[6] = {0xAA, 0xBB, 0xCC, 0x00, 0x01, 0x99};
    sec.onClientConnected(9U, peer5);
    TEST_ASSERT_TRUE(sec.openPairingWindow(60UL));
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_BOND_STORAGE_FULL,
                      sec.onLinkEncrypted(9U, peer5, 0U, true, true));
    TEST_ASSERT_EQUAL_UINT8(app_config::BLE_MAX_BONDS, sec.getBondCount());

    // Unauthorized revocation rejected; authorized revocation succeeds and frees 1 slot
    const uint8_t peer0[6] = {0xAA, 0xBB, 0xCC, 0x00, 0x01, 0U};
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_UNAUTHORIZED, sec.revokeBond(peer0, false));
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_OK, sec.revokeBond(peer0, true));
    TEST_ASSERT_EQUAL_UINT8(app_config::BLE_MAX_BONDS - 1U, sec.getBondCount());

    // Ownership transfer clears all bonds only when physically authorized
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_UNAUTHORIZED, sec.clearAllBondsForOwnershipTransfer(false));
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_OK, sec.clearAllBondsForOwnershipTransfer(true));
    TEST_ASSERT_EQUAL_UINT8(0U, sec.getBondCount());
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_ble_security_enforces_physical_pairing_lesc_and_rbac_separation);
    RUN_TEST(test_ble_bond_storage_full_no_silent_overwrite_and_revocation);
    return UNITY_END();
}
