#include <unity.h>

#include <string.h>

#include "BootValidationManager.h"
#include "ConfigurationMigrationManager.h"
#include "FirmwareManifestValidator.h"
#include "FirmwareRecoveryManager.h"
#include "FirmwareSignatureVerifier.h"
#include "FirmwareUpdateManager.h"
#include "MockKeyValueStore.h"
#include "MockOtaPartitionAdapter.h"
#include "PhysicalAuthorizationService.h"
#include "SecurityAuditService.h"
#include "UpdateSafetyPolicy.h"
#include "version.h"

using namespace tankview;
using namespace tankview::ota;
using namespace tankview::auth;
using namespace tankview::storage;
using namespace tankview::config;

namespace {

class StubClock : public hal::IClock {
public:
    hal::TimeMs nowMs = 1000UL;
    hal::TimeMs millis() const override { return nowMs; }
    hal::TimeUs micros() const override { return nowMs * 1000UL; }
};

class MockCryptoVerifier : public IFirmwareCryptoVerifier {
public:
    bool acceptSignature = true;
    bool verifyEcdsaP256Sha256(const uint8_t* /*payload*/, size_t /*payloadLen*/,
                               const char* signatureBase64,
                               const char* /*publicKeyPem*/) const override {
        return acceptSignature && signatureBase64 != nullptr &&
               strcmp(signatureBase64, "VALID_SIG_BASE64") == 0;
    }
};

FirmwareReleaseManifest makeManifest(const uint8_t* imageData, size_t imageLen,
                                     FirmwareSignatureVerifier& verifier) {
    verifier.beginImageHash();
    verifier.updateImageHash(imageData, imageLen);
    char sha[65] = {0};
    verifier.finishImageHashHex(sha);

    FirmwareReleaseManifest m{};
    m.manifestVersion      = 1U;
    strncpy(m.productId, FW_PRODUCT_ID, sizeof(m.productId) - 1U);
    strncpy(m.hardwareCompat, FW_HW_REV_COMPAT, sizeof(m.hardwareCompat) - 1U);
    strncpy(m.firmwareVersion, "2.0.1-p17", sizeof(m.firmwareVersion) - 1U);
    strncpy(m.buildId, "202612051200", sizeof(m.buildId) - 1U);
    m.imageSizeBytes       = static_cast<uint32_t>(imageLen);
    strncpy(m.imageSha256, sha, sizeof(m.imageSha256) - 1U);
    strncpy(m.signatureAlgorithm, "ECDSA-P256-SHA256", sizeof(m.signatureAlgorithm) - 1U);
    strncpy(m.signatureBase64, "VALID_SIG_BASE64", sizeof(m.signatureBase64) - 1U);
    m.minBootloaderVersion = 1U;
    m.configSchemaVersion  = FW_CONFIG_SCHEMA_VERSION;
    m.storageSchemaVersion = FW_STORAGE_SCHEMA_VERSION;
    strncpy(m.releaseChannel, "prod", sizeof(m.releaseChannel) - 1U);
    m.minSecurityVersion   = FW_SECURITY_VERSION + 1UL;
    return m;
}

}  // namespace

void test_successful_signed_ota_lifecycle_and_downgrade_protection() {
    StubClock clock;
    MockKeyValueStore kv;
    kv.init();
    MockOtaPartitionAdapter part;
    FirmwareManifestValidator validator(&kv);
    MockCryptoVerifier crypto;
    FirmwareSignatureVerifier verifier(&crypto);
    verifier.setPublicKeyOverrideForTest("-----BEGIN PUBLIC KEY-----\nTEST\n-----END PUBLIC KEY-----\n", "test-key");
    UpdateSafetyPolicy safetyPolicy(nullptr, nullptr, nullptr);
    BootValidationManager bootVal(part, &kv);
    FirmwareRecoveryManager rec(nullptr, nullptr, nullptr);
    PhysicalAuthorizationService phys(clock);
    SecurityAuditService audit(clock);
    ConfigurationMigrationManager mig(kv);

    FirmwareUpdateManager mgr(clock, part, validator, verifier, safetyPolicy, bootVal, rec, &phys, &audit, &mig);
    mgr.init(true /* productionBuild */);

    uint8_t img[8192];
    memset(img, 0xA5, sizeof(img));
    FirmwareReleaseManifest m = makeManifest(img, sizeof(img), verifier);

    // 1. Missing physical auth MUST fail
    const FirmwareOpResult noPhys = mgr.beginLocalUpdate(m, nullptr, 1UL, "rest", false);
    TEST_ASSERT_FALSE(noPhys.ok);
    TEST_ASSERT_EQUAL(FirmwareUpdateError::ERR_PHYSICAL_AUTH_REQUIRED, noPhys.error);

    // 2. Valid physical auth + streaming chunks + verify + commit -> READY_TO_REBOOT
    TEST_ASSERT_TRUE(phys.grantPhysicalAuthorization(PhysicalAuthOperation::PHYS_OP_FIRMWARE_UPDATE));
    char code[8] = {0};
    TEST_ASSERT_TRUE(phys.getActiveChallengeForGlcd(code, sizeof(code)));

    const FirmwareOpResult beg = mgr.beginLocalUpdate(m, code, 1UL, "rest", false);
    TEST_ASSERT_TRUE(beg.ok);
    TEST_ASSERT_EQUAL(FirmwareUpdateState::DOWNLOADING, mgr.getState());

    for (size_t off = 0U; off < sizeof(img); off += 2048U) {
        TEST_ASSERT_TRUE(mgr.writeChunk(img + off, 2048U).ok);
    }
    const FirmwareOpResult fin = mgr.finishAndVerify(1UL, "rest");
    TEST_ASSERT_TRUE(fin.ok);
    TEST_ASSERT_EQUAL(FirmwareUpdateState::READY_TO_REBOOT, mgr.getState());
    TEST_ASSERT_TRUE(part.wasCommitted());

    // 3. Cannot cancel after commit
    TEST_ASSERT_FALSE(mgr.cancelUpdate().ok);

    // 4. Reboot requested cleanly
    TEST_ASSERT_TRUE(mgr.commitAndReboot(1UL, "rest").ok);
    TEST_ASSERT_TRUE(part.wasRebootRequested());

    // 5. Downgrade below new security floor MUST be rejected!
    FirmwareReleaseManifest oldM = m;
    oldM.minSecurityVersion = 1UL;
    const ManifestValidationResult dgr = validator.validate(oldM, part.queryPartitionInfo().nextUpdateSizeBytes, true);
    TEST_ASSERT_FALSE(dgr.valid);
    TEST_ASSERT_EQUAL(FirmwareUpdateError::ERR_DOWNGRADE_BLOCKED, dgr.error);
}

void test_tampered_image_oversized_wrong_hw_and_cancel_before_commit() {
    StubClock clock;
    MockKeyValueStore kv;
    kv.init();
    MockOtaPartitionAdapter part;
    FirmwareManifestValidator validator(&kv);
    MockCryptoVerifier crypto;
    FirmwareSignatureVerifier verifier(&crypto);
    verifier.setPublicKeyOverrideForTest("PUB", "test-key");
    UpdateSafetyPolicy safetyPolicy(nullptr, nullptr, nullptr);
    BootValidationManager bootVal(part, &kv);
    FirmwareRecoveryManager rec(nullptr, nullptr, nullptr);

    FirmwareUpdateManager mgr(clock, part, validator, verifier, safetyPolicy, bootVal, rec);
    mgr.init(true);

    uint8_t img[4096];
    memset(img, 0x5A, sizeof(img));
    FirmwareReleaseManifest m = makeManifest(img, sizeof(img), verifier);

    // Wrong hardware revision rejected
    FirmwareReleaseManifest badHw = m;
    strncpy(badHw.hardwareCompat, "V9", sizeof(badHw.hardwareCompat) - 1U);
    TEST_ASSERT_EQUAL(FirmwareUpdateError::ERR_INCOMPATIBLE_HARDWARE,
                      mgr.beginLocalUpdate(badHw, nullptr, 1UL, "rest", true).error);

    // Non-prod channel rejected on prod build
    FirmwareReleaseManifest devCh = m;
    strncpy(devCh.releaseChannel, "dev", sizeof(devCh.releaseChannel) - 1U);
    TEST_ASSERT_EQUAL(FirmwareUpdateError::ERR_CHANNEL_REJECTED,
                      mgr.beginLocalUpdate(devCh, nullptr, 1UL, "rest", true).error);

    // Oversized image rejected
    FirmwareReleaseManifest bigM = m;
    bigM.imageSizeBytes = app_config::OTA_APP_SLOT_CAPACITY_BYTES + 4096UL;
    TEST_ASSERT_EQUAL(FirmwareUpdateError::ERR_IMAGE_TOO_LARGE,
                      mgr.beginLocalUpdate(bigM, nullptr, 1UL, "rest", true).error);

    // Cancel before commit succeeds cleanly
    TEST_ASSERT_TRUE(mgr.beginLocalUpdate(m, nullptr, 1UL, "rest", true).ok);
    TEST_ASSERT_TRUE(mgr.writeChunk(img, 2048U).ok);
    TEST_ASSERT_TRUE(mgr.cancelUpdate().ok);
    TEST_ASSERT_TRUE(part.wasAborted());
    TEST_ASSERT_EQUAL(FirmwareUpdateState::IDLE, mgr.getState());

    // Tampered image byte fails SHA-256 digest verification and never commits!
    TEST_ASSERT_TRUE(mgr.beginLocalUpdate(m, nullptr, 1UL, "rest", true).ok);
    img[100] ^= 0xFFU;
    TEST_ASSERT_TRUE(mgr.writeChunk(img, sizeof(img)).ok);
    const FirmwareOpResult badFin = mgr.finishAndVerify(1UL, "rest");
    TEST_ASSERT_FALSE(badFin.ok);
    TEST_ASSERT_EQUAL(FirmwareUpdateError::ERR_DIGEST_MISMATCH, badFin.error);
    TEST_ASSERT_FALSE(part.wasCommitted());
}

void test_boot_validation_rollback_and_recovery_mode() {
    StubClock clock;
    MockKeyValueStore kv;
    kv.init();
    MockOtaPartitionAdapter part;
    part.setPendingVerify(true);

    FirmwareManifestValidator validator(&kv);
    MockCryptoVerifier crypto;
    FirmwareSignatureVerifier verifier(&crypto);
    UpdateSafetyPolicy safetyPolicy(nullptr, nullptr, nullptr);
    BootValidationManager bootVal(part, &kv);
    FirmwareRecoveryManager rec(nullptr, nullptr, nullptr);

    FirmwareUpdateManager mgr(clock, part, validator, verifier, safetyPolicy, bootVal, rec);
    mgr.init(false);
    TEST_ASSERT_EQUAL(FirmwareUpdateState::VALIDATING_BOOT, mgr.getState());

    // Failed critical storage check during pending verify triggers automatic rollback!
    BootHealthInputs badBoot{};
    badBoot.configLoadedOk      = true;
    badBoot.halInitializedOk    = true;
    badBoot.safetyInitializedOk = true;
    badBoot.pumpControllerOk    = true;
    badBoot.pumpRelaySafeOff    = true;
    badBoot.storageCompatibleOk = false;  // Critical failure!
    badBoot.controlTaskHealthy  = true;
    badBoot.watchdogHealthy     = true;
    badBoot.freeHeapBytes       = 40000UL;
    badBoot.uptimeMs            = 2000UL;
    mgr.tick(badBoot);

    TEST_ASSERT_TRUE(part.wasRolledBack());
    TEST_ASSERT_EQUAL(FirmwareUpdateState::ROLLED_BACK, mgr.getState());

    // Future incompatible config schema triggers restricted recovery mode without wiping data!
    kv.putUInt32(ConfigurationMigrationManager::kMigNamespace,
                 ConfigurationMigrationManager::kKeySchemaVer, 99UL);
    ConfigurationMigrationManager mig(kv);
    const MigrationReport rep = mig.evaluateAndMigrate();
    TEST_ASSERT_TRUE(rep.requiresRecoveryMode);
    TEST_ASSERT_EQUAL(MigrationStatus::MIG_UNSUPPORTED_FUTURE_SCHEMA, rep.status);

    rec.enterRecoveryMode(RecoveryReason::REC_CONFIG_CORRUPTED, rep.detail);
    TEST_ASSERT_TRUE(rec.isRecoveryActive());
    TEST_ASSERT_FALSE(rec.exitRecoveryMode(false));  // Unauthorized exit rejected
    TEST_ASSERT_TRUE(rec.exitRecoveryMode(true));    // Physically authorized exit allowed
}

void setUp() {}
void tearDown() {}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_successful_signed_ota_lifecycle_and_downgrade_protection);
    RUN_TEST(test_tampered_image_oversized_wrong_hw_and_cancel_before_commit);
    RUN_TEST(test_boot_validation_rollback_and_recovery_mode);
    return UNITY_END();
}
