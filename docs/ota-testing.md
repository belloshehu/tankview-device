# TankView 2.0 — Phase 17 Firmware Update & Recovery Testing

## 1. Automated OTA & Recovery Test Matrix (`test/test_phase17_ota_and_recovery/`)
- **Full Signed Lifecycle**: Missing physical auth rejected (`ERR_PHYSICAL_AUTH_REQUIRED`) → valid GLCD challenge → `PREPARING` → `DOWNLOADING` (2 KiB chunks) → `VERIFYING` → `READY_TO_REBOOT` → cancel-after-commit rejected → `REBOOTING`.
- **Tamper & Compatibility Rejection**: Wrong `hardwareCompat` (`ERR_INCOMPATIBLE_HARDWARE`), `dev` channel on `prod` build (`ERR_CHANNEL_REJECTED`), oversized image (`ERR_IMAGE_TOO_LARGE`), tampered firmware byte (`ERR_DIGEST_MISMATCH`, zero commit), security-version downgrade (`ERR_DOWNGRADE_BLOCKED`).
- **Pre-Commit Cancellation**: Cancelling during `DOWNLOADING` aborts inactive slot write cleanly, releases maintenance inhibit without auto-starting pump, and returns to `IDLE`.
- **Boot Validation & Automatic Rollback**: Pending-verify boot with storage failure immediately triggers `markRunningAppInvalidAndRollback()` and transitions to `ROLLED_BACK`.
- **Config Migration & Restricted Recovery Mode**: Future incompatible schema (`v99`) without backup sets `requiresRecoveryMode = true` without erasing NVS; `FirmwareRecoveryManager` rejects unauthorized exit and allows physically authorized exit.

## 2. Verification Honesty Boundary
- **Verified in Phase 17**: Multi-environment ESP32 compilation (`esp32dev`, `esp32dev_prod`, `esp32dev_hwtest`, `esp32dev_staging`), `-Wall -Wextra` Unity suite syntax checks, `6/6` Node.js ECDSA P-256 cryptographic signing tests, `59/59` Dashboard Vitest tests, `build_dashboard.mjs` offline/mock/budget audit, and `mklittlefs` image packing.
- **Pending Physical Hardware Validation (Phase 18 — Requires Explicit Approval)**: Live over-the-air HTTPS upload into `app1` on physical ESP32 (`TV-035DEC`), intentional power-pull mid-upload, physical `ESP_OTA_IMG_PENDING_VERIFY` boot confirmation, live automatic bootloader rollback test, and live TLS handshake heap measurement under `LOCAL_WEB`.
