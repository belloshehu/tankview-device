# TankView 2.0 — Versioned Configuration Migration

## 1. Architecture (`ConfigurationMigrationManager`)
Implemented in `lib/ConfigurationStorage/ConfigurationMigrationManager.{h,cpp}` using NVS namespace `tv_mig`:
- **Schema Detection (`tv_mig/sch_ver`)**: Detects legacy `v1` (`tankview_cfg/sys_cfg_v1`) and dual-slot A/B `v2` (`tv_cfg/{cfg_a_v2,cfg_b_v2}`) configurations without destructive overwrites.
- **Rollback-Safe Pre-OTA Backup (`tv_mig/cfg_bak`)**: Before `FirmwareUpdateManager` commits a new OTA boot partition, `createPreUpdateBackup()` saves a CRC32-verified snapshot of the active configuration blob.
- **Rollback Restoration**: If firmware rolls back to an older version that detects `storedVer > kSupportedConfigSchema`, it automatically attempts `restorePreUpdateBackup()` instead of wiping settings. If no valid backup exists, it flags `requiresRecoveryMode = true` (`MIG_UNSUPPORTED_FUTURE_SCHEMA`) rather than silently applying unsafe defaults.
- **Preserved State Across Migrations**:
  - Sensor calibrations (`tv_cal/*`)
  - Working ST7567 GLCD contrast (`tv_mig/glcd_c`, default `200U`)
  - Immutable manufacturing device identity (`tv_mfg/*`)
  - Ownership & local user accounts (`tv_auth/*`)
  - Active safety lockouts (`tv_saf/saf_meta_v1`)
