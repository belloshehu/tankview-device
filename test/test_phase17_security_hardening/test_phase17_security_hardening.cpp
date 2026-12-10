#include <unity.h>

#include <string.h>

#include "AuthenticationManager.h"
#include "AuthorizationManager.h"
#include "BleSecurityManager.h"
#include "CsrfProtection.h"
#include "DeviceIdentity.h"
#include "FactoryResetManager.h"
#include "MockKeyValueStore.h"
#include "NetworkConfigStore.h"
#include "ProductionLogger.h"
#include "SecurityMiddleware.h"
#include "TransportSecurityManager.h"

using namespace tankview;
using namespace tankview::auth;
using namespace tankview::security;
using namespace tankview::storage;
using namespace tankview::network;
using namespace tankview::identity;
using namespace tankview::diagnostics;
using namespace tankview::ble;

namespace {

class StubClock : public hal::IClock {
public:
    hal::TimeMs nowMs = 1000UL;
    hal::TimeMs millis() const override { return nowMs; }
    hal::TimeUs micros() const override { return nowMs * 1000UL; }
};

bool gCleanupInvoked = false;
void onOwnershipCleanup(void* /*ctx*/) { gCleanupInvoked = true; }

}  // namespace

void test_origin_spoofing_and_delimiter_hardening() {
    // Legitimate local origins pass
    TEST_ASSERT_TRUE(CsrfProtection::isOriginTrusted("https://tankview-035dec.local", "tankview-035dec", true));
    TEST_ASSERT_TRUE(CsrfProtection::isOriginTrusted("https://192.168.0.4", "tankview-035dec", true, "192.168.0.4"));
    TEST_ASSERT_TRUE(CsrfProtection::isOriginTrusted("http://localhost:5173", "tankview-035dec", false));

    // Spoofing attacks MUST be rejected!
    TEST_ASSERT_FALSE(CsrfProtection::isOriginTrusted("https://tankview-035dec.evil.com", "tankview-035dec", true));
    TEST_ASSERT_FALSE(CsrfProtection::isOriginTrusted("https://evil.local.attacker.com", "tankview-035dec", true));
    TEST_ASSERT_FALSE(CsrfProtection::isOriginTrusted("https://192.168.evil.com", "tankview-035dec", true));
    TEST_ASSERT_FALSE(CsrfProtection::isOriginTrusted("https://10.evil.com", "tankview-035dec", true));
    TEST_ASSERT_FALSE(CsrfProtection::isOriginTrusted("https://localhost@evil.com", "tankview-035dec", true));
    TEST_ASSERT_FALSE(CsrfProtection::isOriginTrusted("http://192.168.0.4", "tankview-035dec", true));  // HTTP blocked under TLS!
    TEST_ASSERT_FALSE(CsrfProtection::isOriginTrusted("*", "tankview-035dec", false));
    TEST_ASSERT_FALSE(CsrfProtection::isOriginTrusted("null", "tankview-035dec", false));
}

void test_rbac_default_deny_and_phase17_routes() {
    const auto fwGet = AuthorizationManager::lookupRestEndpoint(api::HttpMethod::HTTP_M_GET, "/api/v1/firmware/status");
    TEST_ASSERT_FALSE(fwGet.isPublic);
    TEST_ASSERT_EQUAL(Permission::PERM_SYSTEM_DIAGNOSTICS, fwGet.requiredPermission);

    const auto fwBegin = AuthorizationManager::lookupRestEndpoint(api::HttpMethod::HTTP_M_POST, "/api/v1/firmware/begin");
    TEST_ASSERT_FALSE(fwBegin.isPublic);
    TEST_ASSERT_TRUE(fwBegin.requiresCsrf);
    TEST_ASSERT_EQUAL(Permission::PERM_FIRMWARE_UPDATE, fwBegin.requiredPermission);
    TEST_ASSERT_TRUE(AuthorizationManager::hasPermission(UserRole::UROLE_ADMINISTRATOR, Permission::PERM_FIRMWARE_UPDATE));
    TEST_ASSERT_FALSE(AuthorizationManager::hasPermission(UserRole::UROLE_OPERATOR, Permission::PERM_FIRMWARE_UPDATE));
    TEST_ASSERT_FALSE(AuthorizationManager::hasPermission(UserRole::UROLE_VIEWER, Permission::PERM_FIRMWARE_UPDATE));

    const auto resetRoute = AuthorizationManager::lookupRestEndpoint(api::HttpMethod::HTTP_M_POST, "/api/v1/system/factory-reset");
    TEST_ASSERT_FALSE(resetRoute.isPublic);
    TEST_ASSERT_TRUE(resetRoute.requiresCsrf);
    TEST_ASSERT_EQUAL(Permission::PERM_FACTORY_RESET, resetRoute.requiredPermission);
    TEST_ASSERT_FALSE(AuthorizationManager::hasPermission(UserRole::UROLE_SERVICE_TECHNICIAN, Permission::PERM_FACTORY_RESET));
}

void test_ownership_transfer_updates_username_and_runs_cleanup() {
    StubClock clock;
    MockKeyValueStore kv;
    kv.init();
    CredentialStore store(kv);
    PasswordHasher hasher(100UL, true);
    UserManager users(store, clock);
    SessionManager sessions(clock, users);
    LoginRateLimiter limiter(clock);
    PhysicalAuthorizationService phys(clock);
    SecurityAuditService audit(clock);
    TransportSecurityManager trans(&kv, true);
    AuthenticationManager mgr(clock, hasher, users, sessions, limiter, phys, audit, trans);
    mgr.init("TV-TEST01");
    mgr.setRequirePhysicalAuthForSetup(false);
    gCleanupInvoked = false;
    mgr.setOwnershipCleanupCallback(onOwnershipCleanup, nullptr);

    const AuthOutcome setup = mgr.completeInitialSetup("oldadmin", "Old Owner", "VeryStrongPassphrase!2026",
                                                       nullptr, "192.168.1.5", SessionAuthMethod::SESS_BEARER_API);
    TEST_ASSERT_TRUE(setup.ok);

    // Transfer ownership with physical GLCD challenge
    TEST_ASSERT_TRUE(phys.grantPhysicalAuthorization(PhysicalAuthOperation::PHYS_OP_OWNERSHIP_TRANSFER));
    char code[8] = {0};
    TEST_ASSERT_TRUE(phys.getActiveChallengeForGlcd(code, sizeof(code)));

    const AuthOutcome xfer = mgr.transferOwnership(code, "newowner", "New Owner",
                                                   "AnotherStrongPassphrase#2026", "rest");
    TEST_ASSERT_TRUE(xfer.ok);
    TEST_ASSERT_TRUE(gCleanupInvoked);
    TEST_ASSERT_EQUAL_STRING("newowner", xfer.username);
    TEST_ASSERT_NULL(users.findByUsername("oldadmin"));
    TEST_ASSERT_NOT_NULL(users.findByUsername("newowner"));
}

void test_ble_auth_works_without_http_tls_and_checks_challenge_nonce() {
    StubClock clock;
    MockKeyValueStore kv;
    kv.init();
    CredentialStore store(kv);
    PasswordHasher hasher(100UL, true);
    UserManager users(store, clock);
    SessionManager sessions(clock, users);
    LoginRateLimiter limiter(clock);
    PhysicalAuthorizationService phys(clock);
    SecurityAuditService audit(clock);
    // Strict production TLS (unprovisioned HTTP tv_tls!)
    TransportSecurityManager trans(&kv, false);
    trans.evaluateProvisioningStatus();
    TEST_ASSERT_FALSE(trans.areAuthenticatedEndpointsPermitted());

    // Pre-create admin directly via UserManager for BLE login test
    PasswordHashRecord h{};
    TEST_ASSERT_TRUE(hasher.hashPassword("BleStrongPassphrase!2026", 24U, h));
    uint32_t adminId = 0UL;
    TEST_ASSERT_EQUAL(UserOpStatus::UOP_OK,
                      users.createInitialAdmin("bleadmin", "BLE Admin", h, 1UL, 0ULL, adminId));

    AuthenticationManager mgr(clock, hasher, users, sessions, limiter, phys, audit, trans);
    mgr.init("TV-BLE01");

    BleSecurityManager bleSec(clock, &mgr, &phys, &audit);
    const uint8_t peer[6] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF};
    bleSec.onClientConnected(1U, peer);
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_OK, bleSec.onLinkEncrypted(1U, peer, 0U, true, true));

    uint8_t nonce[16] = {0};
    BleErrorCode err = BleErrorCode::ERR_OK;
    TEST_ASSERT_TRUE(bleSec.generateChallenge(1U, nonce, err));

    // Wrong challenge echo MUST be rejected (replay protection)
    uint8_t wrongNonce[16] = {0};
    BleSessionState sess{};
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_INVALID_CREDENTIALS,
                      bleSec.authenticateUser(1U, "bleadmin", "BleStrongPassphrase!2026", sess, wrongNonce));

    // Correct nonce succeeds even with HTTP tv_tls unprovisioned!
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_OK,
                      bleSec.authenticateUser(1U, "bleadmin", "BleStrongPassphrase!2026", sess, nonce));
    TEST_ASSERT_TRUE(sess.active);
}

void test_production_logger_redacts_secrets_and_preserves_mfg_identity_on_reset() {
    char redacted[96];
    ProductionLogger::redactMessage("login password=SuperSecret123 token=abcd1234 ok", redacted, sizeof(redacted));
    TEST_ASSERT_NULL(strstr(redacted, "SuperSecret123"));
    TEST_ASSERT_NULL(strstr(redacted, "abcd1234"));
    TEST_ASSERT_NOT_NULL(strstr(redacted, "[REDACTED]"));

    MockKeyValueStore kv;
    kv.init();
    DeviceIdentityService id;
    id.init(nullptr, &kv);
    TEST_ASSERT_TRUE(id.provisionManufacturingData(&kv, "TV2-SN-20260001", "V2", "BATCH-A"));

    NetworkConfigStore netStore(kv);
    char ap1[16] = {0};
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, netStore.getOrCreateDeviceApPassword(ap1, sizeof(ap1)));

    StubClock clock;
    PhysicalAuthorizationService phys(clock);
    FactoryResetDependencies deps{};
    deps.kv           = &kv;
    deps.networkStore = &netStore;
    deps.physicalAuth = &phys;
    deps.identity     = &id;
    FactoryResetManager resetMgr(deps);

    // Full factory reset without physical auth MUST fail
    const FactoryResetResult denied = resetMgr.executeReset(
        FactoryResetScope::RESET_FULL_FACTORY, nullptr, false, 1UL, "rest");
    TEST_ASSERT_FALSE(denied.ok);
    TEST_ASSERT_EQUAL(FactoryResetStatus::FR_PHYSICAL_AUTH_REQUIRED, denied.status);

    // Full factory reset with physical auth succeeds & preserves manufacturing serial!
    TEST_ASSERT_TRUE(phys.grantPhysicalAuthorization(PhysicalAuthOperation::PHYS_OP_FACTORY_RESET));
    char code[8] = {0};
    TEST_ASSERT_TRUE(phys.getActiveChallengeForGlcd(code, sizeof(code)));
    const FactoryResetResult ok = resetMgr.executeReset(
        FactoryResetScope::RESET_FULL_FACTORY, code, false, 1UL, "rest");
    TEST_ASSERT_TRUE(ok.ok);
    TEST_ASSERT_TRUE(ok.manufacturingIdentityPreserved);

    DeviceIdentityService idReload;
    idReload.init(nullptr, &kv);
    TEST_ASSERT_EQUAL_STRING("TV2-SN-20260001", idReload.getSerialNumber());
}

void setUp() {}
void tearDown() {}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_origin_spoofing_and_delimiter_hardening);
    RUN_TEST(test_rbac_default_deny_and_phase17_routes);
    RUN_TEST(test_ownership_transfer_updates_username_and_runs_cleanup);
    RUN_TEST(test_ble_auth_works_without_http_tls_and_checks_challenge_nonce);
    RUN_TEST(test_production_logger_redacts_secrets_and_preserves_mfg_identity_on_reset);
    return UNITY_END();
}
