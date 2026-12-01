#include <string.h>
#include <unity.h>

#include "AuthenticationManager.h"
#include "MenuManager.h"
#include "MockBoardHal.h"
#include "MockConfigurationStorage.h"
#include "MockGraphicalDisplay.h"
#include "MockKeyValueStore.h"
#include "PumpController.h"
#include "SafetyManager.h"
#include "SensorConfigurationService.h"
#include "SensorManager.h"

using namespace tankview::auth;
using namespace tankview::config;
using namespace tankview::display;
using namespace tankview::hal;
using namespace tankview::pump;
using namespace tankview::safety;
using namespace tankview::sensors;
using namespace tankview::storage;
using namespace tankview::ui;

namespace {

void test_physical_challenge_scope_ttl_single_use_and_attempts() {
    MockClock clock;
    clock.setMillis(1000UL);
    PhysicalAuthorizationService phys(clock);

    // 1. Grant challenge scoped strictly to PASSWORD_RECOVERY (60 s TTL)
    TEST_ASSERT_TRUE(phys.grantPhysicalAuthorization(PhysicalAuthOperation::PHYS_OP_PASSWORD_RECOVERY, 60UL));
    TEST_ASSERT_TRUE(phys.isActive());
    char code[12] = {0};
    TEST_ASSERT_TRUE(phys.getActiveChallengeForGlcd(code, sizeof(code)));
    TEST_ASSERT_EQUAL_UINT32(6U, static_cast<uint32_t>(strlen(code)));

    // 2. Wrong operation MUST fail even with exact valid code!
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(PhysicalAuthVerifyStatus::PVERIFY_WRONG_OPERATION),
        static_cast<int>(phys.consumeAuthorization(PhysicalAuthOperation::PHYS_OP_OWNERSHIP_TRANSFER, code)));

    // 3. Valid op + valid code succeeds ONCE, then replay MUST fail!
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(PhysicalAuthVerifyStatus::PVERIFY_OK),
        static_cast<int>(phys.consumeAuthorization(PhysicalAuthOperation::PHYS_OP_PASSWORD_RECOVERY, code)));
    TEST_ASSERT_FALSE(phys.isActive());
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(PhysicalAuthVerifyStatus::PVERIFY_NO_ACTIVE_GRANT),
        static_cast<int>(phys.consumeAuthorization(PhysicalAuthOperation::PHYS_OP_PASSWORD_RECOVERY, code)));

    // 4. Expiration test
    TEST_ASSERT_TRUE(phys.grantPhysicalAuthorization(PhysicalAuthOperation::PHYS_OP_PASSWORD_RECOVERY, 30UL));
    TEST_ASSERT_TRUE(phys.getActiveChallengeForGlcd(code, sizeof(code)));
    clock.advanceMs(31000UL);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(PhysicalAuthVerifyStatus::PVERIFY_EXPIRED),
        static_cast<int>(phys.consumeAuthorization(PhysicalAuthOperation::PHYS_OP_PASSWORD_RECOVERY, code)));

    // 5. Max 3 wrong attempts invalidates challenge immediately
    TEST_ASSERT_TRUE(phys.grantPhysicalAuthorization(PhysicalAuthOperation::PHYS_OP_PASSWORD_RECOVERY, 180UL));
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(PhysicalAuthVerifyStatus::PVERIFY_CODE_MISMATCH),
        static_cast<int>(phys.consumeAuthorization(PhysicalAuthOperation::PHYS_OP_PASSWORD_RECOVERY, "000000")));
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(PhysicalAuthVerifyStatus::PVERIFY_CODE_MISMATCH),
        static_cast<int>(phys.consumeAuthorization(PhysicalAuthOperation::PHYS_OP_PASSWORD_RECOVERY, "000000")));
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(PhysicalAuthVerifyStatus::PVERIFY_ATTEMPTS_EXCEEDED),
        static_cast<int>(phys.consumeAuthorization(PhysicalAuthOperation::PHYS_OP_PASSWORD_RECOVERY, "000000")));
    TEST_ASSERT_FALSE(phys.isActive());
}

void test_offline_recovery_ownership_transfer_and_audit_redaction() {
    MockClock clock;
    clock.setMillis(2000UL);
    MockKeyValueStore kv;
    kv.init();
    // Pre-populate unrelated operational calibration key in another namespace to prove preservation!
    const uint8_t calTag[4] = {0x42, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL_INT(static_cast<int>(StorageResult::SUCCESS),
                          static_cast<int>(kv.putBytes("tv_cfg", "cal_rev", calTag, sizeof(calTag))));

    CredentialStore store(kv);
    PasswordHasher hasher(50UL, true);
    UserManager users(store, clock);
    SessionManager sessions(clock, users);
    LoginRateLimiter loginRl(clock);
    PhysicalAuthorizationService phys(clock);
    SecurityAuditService audit(clock);
    TransportSecurityManager trans(&kv, true);
    AuthenticationManager authMgr(clock, hasher, users, sessions, loginRl, phys, audit, trans);
    authMgr.init("TV-REC01");
    authMgr.setRequirePhysicalAuthForSetup(false);

    const char* oldPw = "Old-Owner-Secret-Passphrase-2026!";
    const char* recPw = "Recovered-Cistern-Passphrase-2026!!";
    AuthOutcome s0    = authMgr.completeInitialSetup("admin", "Admin", oldPw, nullptr, "192.168.1.5",
                                                     SessionAuthMethod::SESS_BEARER_API);
    TEST_ASSERT_TRUE(s0.ok);
    TEST_ASSERT_TRUE(authMgr.createUserAccount(s0.userId, "oper1", "Op", UserRole::UROLE_OPERATOR,
                                               "Operator-Secret-Passphrase-2026!")
                         .ok);

    // 1. Offline password recovery with physical challenge
    TEST_ASSERT_TRUE(phys.grantPhysicalAuthorization(PhysicalAuthOperation::PHYS_OP_PASSWORD_RECOVERY));
    char recCode[12] = {0};
    TEST_ASSERT_TRUE(phys.getActiveChallengeForGlcd(recCode, sizeof(recCode)));
    AuthOutcome recOut = authMgr.completePasswordRecovery(recCode, recPw);
    TEST_ASSERT_TRUE(recOut.ok);

    // Old session revoked, new password works, unrelated calibration preserved!
    TEST_ASSERT_FALSE(authMgr.validateBearerToken(s0.rawTokenHex, false).valid);
    TEST_ASSERT_TRUE(authMgr.authenticateCredentials("admin", recPw,
                                                     SessionAuthMethod::SESS_BEARER_API,
                                                     "192.168.1.5")
                         .ok);
    uint8_t calOut[4] = {0};
    size_t calLen     = 0U;
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(StorageResult::SUCCESS),
        static_cast<int>(kv.getBytes("tv_cfg", "cal_rev", calOut, sizeof(calOut), calLen)));
    TEST_ASSERT_EQUAL_UINT32(4U, static_cast<uint32_t>(calLen));
    TEST_ASSERT_EQUAL_UINT8(0x42U, calOut[0]);

    // 2. Ownership transfer deletes old non-admin users and revokes all sessions
    TEST_ASSERT_TRUE(phys.grantPhysicalAuthorization(PhysicalAuthOperation::PHYS_OP_OWNERSHIP_TRANSFER));
    char xferCode[12] = {0};
    TEST_ASSERT_TRUE(phys.getActiveChallengeForGlcd(xferCode, sizeof(xferCode)));
    AuthOutcome xfer = authMgr.transferOwnership(xferCode, "newowner", "New Owner",
                                                 "Fresh-Cistern-Master-Key-2026!!");
    TEST_ASSERT_TRUE(xfer.ok);
    TEST_ASSERT_NULL(users.findByUsername("oper1"));
    TEST_ASSERT_EQUAL_UINT32(0U, static_cast<uint32_t>(sessions.getActiveSessionCount()));

    // 3. Audit log MUST NEVER contain passwords, recovery codes, or session tokens!
    for (size_t i = 0U; i < audit.getCount(); ++i) {
        const SecurityAuditRecord* r = audit.getLatest(i);
        TEST_ASSERT_NOT_NULL(r);
        TEST_ASSERT_NULL(strstr(r->detail, oldPw));
        TEST_ASSERT_NULL(strstr(r->detail, recPw));
        TEST_ASSERT_NULL(strstr(r->detail, recCode));
        TEST_ASSERT_NULL(strstr(r->detail, xferCode));
        TEST_ASSERT_NULL(strstr(r->detail, s0.rawTokenHex));
    }

    // 4. Rate-limiting repetitive non-critical failure audit events prevents flood!
    const uint32_t beforeTotal = audit.getTotalRecorded();
    for (int i = 0; i < 10; ++i) {
        audit.recordEvent(SecurityAuditEventType::AUDIT_LOGIN_FAILED, 0UL, "login", false,
                          "invalid_credentials", false);
    }
    TEST_ASSERT_LESS_THAN_UINT32(beforeTotal + 5UL, audit.getTotalRecorded());
    TEST_ASSERT_GREATER_THAN_UINT32(0UL, audit.getSuppressedByRateLimit());
}

void test_glcd_security_menu_physical_auth_and_critical_fault_priority() {
    MockClock clock;
    clock.setMillis(1000UL);
    MockRelay relay(true, false);
    SensorManager sensorMgr(clock);
    SafetyManager safetyMgr(clock, sensorMgr, nullptr, nullptr, nullptr, nullptr, true);
    safetyMgr.init(SafetyPolicyConfig::createProductionDefault());
    PumpController pumpCtrl(relay, clock, sensorMgr, safetyMgr, false);
    MockConfigurationStorage cfgStore;
    SensorConfigurationService cfgSvc(sensorMgr, pumpCtrl, cfgStore);
    cfgSvc.loadOrApplyFactoryDefaults();

    MockKeyValueStore kv;
    CredentialStore store(kv);
    PasswordHasher hasher(40UL, true);
    UserManager users(store, clock);
    SessionManager sessions(clock, users);
    LoginRateLimiter loginRl(clock);
    PhysicalAuthorizationService phys(clock);
    SecurityAuditService audit(clock);
    TransportSecurityManager trans(&kv, true);
    AuthenticationManager authMgr(clock, hasher, users, sessions, loginRl, phys, audit, trans);
    authMgr.init("TV-UI01");

    MenuManager menu(sensorMgr, pumpCtrl, cfgSvc, clock);
    menu.attachSafetyServices(&safetyMgr);
    menu.attachAuthenticationServices(&authMgr, &phys);
    MockGraphicalDisplay disp;
    disp.init();

    // Navigate: HOME -> MAIN_MENU -> index 6 (Security) -> SECURITY_MENU
    menu.onButtonEvent({ButtonId::SW1, ButtonEventType::LONG_PRESS, clock.millis(), 1200UL});
    TEST_ASSERT_EQUAL_INT(static_cast<int>(MenuView::MAIN_MENU), static_cast<int>(menu.getCurrentView()));
    for (int i = 0; i < 6; ++i) {
        menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, clock.millis(), 50UL});
    }
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, clock.millis(), 50UL});
    TEST_ASSERT_EQUAL_INT(static_cast<int>(MenuView::SECURITY_MENU),
                          static_cast<int>(menu.getCurrentView()));

    // Index 1 ("Auth setup") grants physical setup challenge & opens PHYSICAL_AUTH_PROMPT!
    menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, clock.millis(), 50UL});
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, clock.millis(), 50UL});
    TEST_ASSERT_EQUAL_INT(static_cast<int>(MenuView::PHYSICAL_AUTH_PROMPT),
                          static_cast<int>(menu.getCurrentView()));
    TEST_ASSERT_TRUE(phys.isActive());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(PhysicalAuthOperation::PHYS_OP_INITIAL_ADMIN_SETUP),
                          static_cast<int>(phys.getActiveOperation()));

    disp.clear();
    menu.render(disp, clock.millis());
    TEST_ASSERT_TRUE(disp.hasRenderedTextContaining("Physical Auth"));
    TEST_ASSERT_TRUE(disp.hasRenderedTextContaining("CODE:"));

    // Back to SECURITY_MENU -> index 4 ("Revoke all") opens CONFIRMATION with Cancel default!
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::LONG_PRESS, clock.millis(), 1200UL});
    for (int i = 0; i < 4; ++i) {
        menu.onButtonEvent({ButtonId::SW1, ButtonEventType::SHORT_CLICK, clock.millis(), 50UL});
    }
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::SHORT_CLICK, clock.millis(), 50UL});
    TEST_ASSERT_EQUAL_INT(static_cast<int>(MenuView::CONFIRMATION),
                          static_cast<int>(menu.getCurrentView()));
    TEST_ASSERT_FALSE(menu.isConfirmOptionHighlighted());  // Safe default: Cancel!

    // Critical fault alert takes strict priority over normal home monitoring!
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::LONG_PRESS, clock.millis(), 1200UL});
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::LONG_PRESS, clock.millis(), 1200UL});
    menu.onButtonEvent({ButtonId::SW2, ButtonEventType::LONG_PRESS, clock.millis(), 1200UL});
    safetyMgr.triggerEmergencyStop(clock.millis());
    disp.clear();
    menu.render(disp, clock.millis());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(MenuView::CRITICAL_FAULT_ALERT),
                          static_cast<int>(menu.getCurrentView()));
}

}  // namespace

void setUp() {}
void tearDown() {}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_physical_challenge_scope_ttl_single_use_and_attempts);
    RUN_TEST(test_offline_recovery_ownership_transfer_and_audit_redaction);
    RUN_TEST(test_glcd_security_menu_physical_auth_and_critical_fault_priority);
    return UNITY_END();
}
