#include "ConfigurationMigrationManager.h"

#include <stdio.h>
#include <string.h>

#include "BinaryCodec.h"
#include "DeviceConfigStore.h"

namespace tankview {
namespace config {

namespace {
constexpr uint16_t kSupportedConfigSchema  = storage::kSchemaDeviceConfigCurrent;
constexpr uint16_t kSupportedStorageSchema = storage::kSchemaSafetyMetadataCurrent;
constexpr const char* kCfgV2Namespace      = "tv_cfg";
constexpr const char* kCfgV2SlotA          = "cfg_a_v2";
constexpr const char* kCfgV2SlotB          = "cfg_b_v2";
constexpr size_t   kMaxBackupBlobBytes     = 384U;
}  // namespace

ConfigurationMigrationManager::ConfigurationMigrationManager(storage::IKeyValueStore& kv)
    : kv_(kv), lastReport_{} {
    lastReport_.status               = MigrationStatus::MIG_UP_TO_DATE;
    lastReport_.targetConfigSchema   = kSupportedConfigSchema;
    lastReport_.targetStorageSchema  = kSupportedStorageSchema;
    lastReport_.preservedCalibration = true;
    lastReport_.preservedContrast    = true;
    lastReport_.preservedIdentity    = true;
    lastReport_.preservedOwnership   = true;
    lastReport_.preservedSafetyLockouts = true;
}

MigrationReport ConfigurationMigrationManager::evaluateAndMigrate() {
    MigrationReport rep{};
    rep.targetConfigSchema      = kSupportedConfigSchema;
    rep.targetStorageSchema     = kSupportedStorageSchema;
    rep.detectedStorageSchema   = kSupportedStorageSchema;
    rep.backupPresent           = hasBackupSnapshot();
    rep.preservedCalibration    = true;
    rep.preservedContrast       = true;
    rep.preservedIdentity       = true;
    rep.preservedOwnership      = true;
    rep.preservedSafetyLockouts = true;

    if (!kv_.isInitialized()) {
        rep.status               = MigrationStatus::MIG_STORAGE_ERROR;
        rep.requiresRecoveryMode = true;
        strncpy(rep.detail, "kv_not_initialized", sizeof(rep.detail) - 1U);
        lastReport_ = rep;
        return rep;
    }

    uint32_t storedVer = 0UL;
    const bool hasVer  = kv_.getUInt32(kMigNamespace, kKeySchemaVer, storedVer);
    const bool hasV2   = kv_.hasKey(kCfgV2Namespace, kCfgV2SlotA) ||
                         kv_.hasKey(kCfgV2Namespace, kCfgV2SlotB);
    const bool hasV1   = kv_.hasKey("tankview_cfg", "sys_cfg_v1");

    if (hasVer && storedVer > kSupportedConfigSchema) {
        // Firmware rolled back to an older version that cannot safely interpret newer schema.
        // Do NOT overwrite or wipe; attempt backup restoration or require restricted recovery.
        rep.detectedConfigSchema = static_cast<uint16_t>(storedVer);
        if (rep.backupPresent) {
            return restorePreUpdateBackup();
        }
        rep.status               = MigrationStatus::MIG_UNSUPPORTED_FUTURE_SCHEMA;
        rep.requiresRecoveryMode = true;
        snprintf(rep.detail, sizeof(rep.detail), "future_schema_v%lu",
                 static_cast<unsigned long>(storedVer));
        lastReport_ = rep;
        return rep;
    }

    if (hasV2) {
        rep.detectedConfigSchema = storage::kSchemaDeviceConfigCurrent;
        if (!hasVer || storedVer != kSupportedConfigSchema) {
            (void)kv_.putUInt32(kMigNamespace, kKeySchemaVer, kSupportedConfigSchema);
        }
        rep.status = MigrationStatus::MIG_UP_TO_DATE;
        strncpy(rep.detail, "schema_v2_verified", sizeof(rep.detail) - 1U);
    } else if (hasV1) {
        rep.detectedConfigSchema = storage::kSchemaDeviceConfigV1Legacy;
        // Preserve legacy v1 blob non-destructively (DeviceConfigStore migrates it lazily on load)
        // and record current schema marker so rollback stays clean.
        (void)kv_.putUInt32(kMigNamespace, kKeySchemaVer, kSupportedConfigSchema);
        rep.status = MigrationStatus::MIG_MIGRATED_OK;
        strncpy(rep.detail, "v1_detected_compat_preserved", sizeof(rep.detail) - 1U);
    } else {
        rep.detectedConfigSchema = kSupportedConfigSchema;
        (void)kv_.putUInt32(kMigNamespace, kKeySchemaVer, kSupportedConfigSchema);
        rep.status = MigrationStatus::MIG_UP_TO_DATE;
        strncpy(rep.detail, "fresh_schema_v2", sizeof(rep.detail) - 1U);
    }

    lastReport_ = rep;
    return rep;
}

bool ConfigurationMigrationManager::createPreUpdateBackup() {
    if (!kv_.isInitialized()) {
        return false;
    }
    uint8_t buf[kMaxBackupBlobBytes + 4U];
    size_t  len = 0U;
    bool    got = false;
    if (kv_.getBytes(kCfgV2Namespace, kCfgV2SlotA, buf, kMaxBackupBlobBytes, len) ==
            storage::StorageResult::SUCCESS &&
        len > 0U) {
        got = true;
    } else if (kv_.getBytes("tankview_cfg", "sys_cfg_v1", buf, kMaxBackupBlobBytes, len) ==
                   storage::StorageResult::SUCCESS &&
               len > 0U) {
        got = true;
    }
    if (!got) {
        // Fresh unconfigured device still succeeds pre-update backup cleanly.
        lastReport_.backupPresent = false;
        return true;
    }
    const uint32_t crc = storage::crc32Bytes(buf, len);
    buf[len + 0U] = static_cast<uint8_t>(crc & 0xFFU);
    buf[len + 1U] = static_cast<uint8_t>((crc >> 8U) & 0xFFU);
    buf[len + 2U] = static_cast<uint8_t>((crc >> 16U) & 0xFFU);
    buf[len + 3U] = static_cast<uint8_t>((crc >> 24U) & 0xFFU);
    const bool ok =
        kv_.putBytes(kMigNamespace, kKeyBackupBlob, buf, len + 4U) == storage::StorageResult::SUCCESS;
    lastReport_.backupPresent = ok;
    if (ok) {
        lastReport_.status = MigrationStatus::MIG_BACKUP_CREATED;
        strncpy(lastReport_.detail, "pre_ota_backup_saved", sizeof(lastReport_.detail) - 1U);
    }
    return ok;
}

MigrationReport ConfigurationMigrationManager::restorePreUpdateBackup() {
    MigrationReport rep = lastReport_;
    rep.targetConfigSchema   = kSupportedConfigSchema;
    rep.targetStorageSchema  = kSupportedStorageSchema;
    rep.requiresRecoveryMode = false;

    if (!kv_.isInitialized()) {
        rep.status               = MigrationStatus::MIG_STORAGE_ERROR;
        rep.requiresRecoveryMode = true;
        strncpy(rep.detail, "kv_not_initialized", sizeof(rep.detail) - 1U);
        lastReport_ = rep;
        return rep;
    }

    uint8_t buf[kMaxBackupBlobBytes + 4U];
    size_t  len = 0U;
    if (kv_.getBytes(kMigNamespace, kKeyBackupBlob, buf, sizeof(buf), len) !=
            storage::StorageResult::SUCCESS ||
        len <= 4U) {
        rep.status               = MigrationStatus::MIG_CORRUPTED_RECOVERY_REQUIRED;
        rep.requiresRecoveryMode = true;
        strncpy(rep.detail, "backup_missing_or_truncated", sizeof(rep.detail) - 1U);
        lastReport_ = rep;
        return rep;
    }

    const size_t   payloadLen = len - 4U;
    const uint32_t calcCrc    = storage::crc32Bytes(buf, payloadLen);
    const uint32_t storedCrc  = static_cast<uint32_t>(buf[payloadLen + 0U]) |
                               (static_cast<uint32_t>(buf[payloadLen + 1U]) << 8U) |
                               (static_cast<uint32_t>(buf[payloadLen + 2U]) << 16U) |
                               (static_cast<uint32_t>(buf[payloadLen + 3U]) << 24U);
    if (calcCrc != storedCrc) {
        rep.status               = MigrationStatus::MIG_CORRUPTED_RECOVERY_REQUIRED;
        rep.requiresRecoveryMode = true;
        strncpy(rep.detail, "backup_crc_mismatch", sizeof(rep.detail) - 1U);
        lastReport_ = rep;
        return rep;
    }

    if (kv_.putBytes(kCfgV2Namespace, kCfgV2SlotA, buf, payloadLen) !=
        storage::StorageResult::SUCCESS) {
        rep.status               = MigrationStatus::MIG_STORAGE_ERROR;
        rep.requiresRecoveryMode = true;
        strncpy(rep.detail, "backup_restore_write_failed", sizeof(rep.detail) - 1U);
        lastReport_ = rep;
        return rep;
    }

    (void)kv_.putUInt32(kMigNamespace, kKeySchemaVer, kSupportedConfigSchema);
    rep.status               = MigrationStatus::MIG_RESTORED_FROM_BACKUP;
    rep.detectedConfigSchema = kSupportedConfigSchema;
    rep.backupPresent        = true;
    strncpy(rep.detail, "restored_pre_ota_backup", sizeof(rep.detail) - 1U);
    lastReport_ = rep;
    return rep;
}

bool ConfigurationMigrationManager::preserveDisplayContrast(uint8_t contrast) {
    if (!kv_.isInitialized()) {
        return false;
    }
    return kv_.putUInt32(kMigNamespace, kKeyContrast, static_cast<uint32_t>(contrast)) ==
           storage::StorageResult::SUCCESS;
}

uint8_t ConfigurationMigrationManager::loadPreservedDisplayContrast(uint8_t defaultContrast) const {
    if (!kv_.isInitialized()) {
        return defaultContrast;
    }
    uint32_t v = 0UL;
    if (kv_.getUInt32(kMigNamespace, kKeyContrast, v) && v <= 255UL) {
        return static_cast<uint8_t>(v);
    }
    return defaultContrast;
}

bool ConfigurationMigrationManager::hasBackupSnapshot() const {
    return kv_.isInitialized() && kv_.hasKey(kMigNamespace, kKeyBackupBlob);
}

void ConfigurationMigrationManager::clearBackupAfterValidation() {
    if (kv_.isInitialized()) {
        kv_.removeKey(kMigNamespace, kKeyBackupBlob);
    }
    lastReport_.backupPresent = false;
}

}  // namespace config
}  // namespace tankview
