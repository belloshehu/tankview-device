#ifndef TANKVIEW_CONFIGURATION_MIGRATION_MANAGER_H
#define TANKVIEW_CONFIGURATION_MIGRATION_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#include "IKeyValueStore.h"
#include "SchemaVersions.h"

namespace tankview {
namespace config {

enum class MigrationStatus : uint8_t {
    MIG_UP_TO_DATE = 0,
    MIG_MIGRATED_OK,
    MIG_BACKUP_CREATED,
    MIG_RESTORED_FROM_BACKUP,
    MIG_UNSUPPORTED_FUTURE_SCHEMA,
    MIG_CORRUPTED_RECOVERY_REQUIRED,
    MIG_STORAGE_ERROR
};

struct MigrationReport {
    MigrationStatus status;
    uint16_t        detectedConfigSchema;
    uint16_t        targetConfigSchema;
    uint16_t        detectedStorageSchema;
    uint16_t        targetStorageSchema;
    bool            backupPresent;
    bool            requiresRecoveryMode;
    bool            preservedCalibration;
    bool            preservedContrast;
    bool            preservedIdentity;
    bool            preservedOwnership;
    bool            preservedSafetyLockouts;
    char            detail[48];
};

// Consolidates versioned configuration detection, recoverable pre-OTA snapshot backup,
// rollback-safe schema compatibility checks, and fail-safe recovery signaling (Phase 17 Sec 24).
// Never erases calibrations, GLCD contrast, device identity, ownership, or safety lockouts,
// and never restores unsafe defaults silently on migration failure.
class ConfigurationMigrationManager {
public:
    static constexpr const char* kMigNamespace  = "tv_mig";
    static constexpr const char* kKeySchemaVer  = "sch_ver";
    static constexpr const char* kKeyBackupBlob = "cfg_bak";
    static constexpr const char* kKeyContrast   = "glcd_c";

    explicit ConfigurationMigrationManager(storage::IKeyValueStore& kv);

    // Evaluates installed schema compatibility at boot; enters recovery requirement if future
    // incompatible schema or unrecoverable corruption is detected.
    MigrationReport evaluateAndMigrate();

    // Captures a recoverable pre-update snapshot before an OTA upgrade commits (rollback-safe).
    bool createPreUpdateBackup();

    // Restores the pre-update snapshot after an OTA rollback if present and valid.
    MigrationReport restorePreUpdateBackup();

    // Persists & preserves verified working GLCD contrast (default 200U) across updates.
    bool preserveDisplayContrast(uint8_t contrast);
    uint8_t loadPreservedDisplayContrast(uint8_t defaultContrast = 200U) const;

    bool hasBackupSnapshot() const;
    void clearBackupAfterValidation();

    const MigrationReport& getLastReport() const { return lastReport_; }

private:
    storage::IKeyValueStore& kv_;
    MigrationReport          lastReport_;
};

}  // namespace config
}  // namespace tankview

#endif  // TANKVIEW_CONFIGURATION_MIGRATION_MANAGER_H
