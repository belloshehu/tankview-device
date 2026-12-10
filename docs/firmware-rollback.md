# TankView 2.0 — Firmware Boot Validation, Rollback & Anti-Downgrade

## 1. Post-Boot Offline Validation (`BootValidationManager`)
When booting into a newly flashed OTA slot (`ESP_OTA_IMG_PENDING_VERIFY`), `BootValidationManager` runs entirely offline (zero internet requirement) and never energizes the pump relay:
1. Increments persistent crash counter `tv_ota/boot_fail` during early boot.
2. Evaluates critical health checks: configuration loaded cleanly, HAL/display initialized, `SafetyManager` & `PumpController` initialized, `GPIO25` pump relay verified OFF (`!gPumpRelay.isEnergized()`), `datafs` storage mounted/compatible, Core 1 `ControlSafety` missed deadlines `< 5`, TWDT healthy, and free heap `>= OTA_MIN_FREE_HEAP_BYTES` (`24 KiB`).
3. If any critical check fails during `PENDING_VERIFY`, immediately calls `esp_ota_mark_app_invalid_rollback_and_reboot()`.
4. After surviving the `10 s` stability window (`OTA_BOOT_VALIDATE_WINDOW_MS`), calls `esp_ota_mark_app_valid_cancel_rollback()`, clears `tv_ota/boot_fail`, and clears the temporary pre-OTA config backup.

## 2. Automatic & Manual Rollback
- **Automatic Hardware Bootloader Rollback**: If the new image panics, triggers WDT, or loses power before `esp_ota_mark_app_valid_cancel_rollback()`, the ESP-IDF bootloader (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=1`) automatically reverts to the previous valid OTA slot on the next reboot.
- **Authorized Manual Rollback**: Administrators may invoke `POST /api/v1/firmware/rollback`, which restores any `tv_mig/cfg_bak` pre-update snapshot and rolls back to the previous validated slot.
- **Safety Lockout Preservation**: `SafetyManager` lockout state transitions are persisted continuously to `tv_saf/saf_meta_v1` in `networkTaskStep()` so active lockouts survive both OTA reboots and rollbacks.

## 3. Downgrade Protection Distinction
- **Software Security Version Floor (`tv_ota/min_sec`)**: Enforced by `FirmwareManifestValidator` — rejects any manifest where `minSecurityVersion < minSecFloor_`, logging `AUDIT_FIRMWARE_DOWNGRADE_BLOCKED`.
- **Ordinary Version Rollback vs. Security Downgrade**: Patching within the same `minSecurityVersion` permits authorized recovery, while downgrading past a security floor is blocked.
- **Hardware eFuse Anti-Rollback**: **DISABLED** (`efuseAntiRollbackEnabled: false`); no eFuses are burned without explicit approval.
