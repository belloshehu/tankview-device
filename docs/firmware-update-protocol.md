# TankView 2.0 — Firmware Update Protocol (REST, Streaming & BLE)

## 1. Local Authenticated REST & Streaming Endpoints
All mutating firmware endpoints require **Administrator** role (`PERM_FIRMWARE_UPDATE`), valid session, CSRF token, Origin validation, and TLS (`DEC-SEC-01`). ArduinoOTA is strictly disabled.

| Method & Path | Permission | Purpose |
|---|---|---|
| `GET /api/v1/firmware/status` | `PERM_SYSTEM_DIAGNOSTICS` | Current version, build/git/channel, active/target OTA slot & capacity, state, progress `%`, rollback/recovery status, last result |
| `POST /api/v1/firmware/begin` | `PERM_FIRMWARE_UPDATE` + CSRF + `PHYS_OP_FIRMWARE_UPDATE` | Validates signed `release-manifest.json` + GLCD 6-char challenge, checks pump safety & `ResourceManager`, opens inactive OTA partition |
| `POST /api/v1/firmware/upload` | `PERM_FIRMWARE_UPDATE` + CSRF | Streams raw `application/octet-stream` binary in `2,048 B` chunks directly into `esp_ota_write()` + streaming SHA-256, verifies ECDSA P-256 signature, saves pre-OTA config backup, commits boot partition |
| `POST /api/v1/firmware/cancel` | `PERM_FIRMWARE_UPDATE` + CSRF | Safely aborts update & releases maintenance inhibit **only prior to commit** (`READY_TO_REBOOT` cannot be cancelled) |
| `POST /api/v1/firmware/reboot` | `PERM_FIRMWARE_UPDATE` + CSRF | Reboots into committed inactive slot when state is `READY_TO_REBOOT` |
| `POST /api/v1/firmware/rollback` | `PERM_FIRMWARE_UPDATE` + CSRF | Restores pre-OTA config backup (if present) and triggers `esp_ota_mark_app_invalid_rollback_and_reboot()` |
| `GET /api/v1/security/status` | `PERM_SYSTEM_DIAGNOSTICS` | Honest TLS cert status/fingerprint, signed OTA status, and hardware Secure Boot / Flash Encryption / NVS Encryption status (`false` on dev) |

## 2. BLE Firmware Status Extension (Zero New GATT Characteristics)
- **Capability bits (`BleCapabilityFlags`)**: `BLE_CAP_SIGNED_OTA (0x0400)`, `BLE_CAP_OTA_ROLLBACK (0x0800)`.
- **Subscription bit (`BleSubscriptionMask`)**: `BLE_SUB_OTA_EVENTS (0x0100)`.
- **Opcodes (`BleMsgType`)**: `MSG_OTA_STATUS_REQ (0x76)`, `MSG_OTA_STATUS_RSP (0x77)`, `MSG_OTA_PROGRESS_EV (0x78)` over existing Control/Telemetry characteristics using existing LESC+MITM + Layer-2 RBAC (`PERM_DEVICE_READ`).

## 3. Future Remote HTTPS OTA Readiness (Phase 19)
`IRemoteUpdateClient` (`lib/FirmwareUpdate/UpdateTransportAdapter.h`) defines `checkLatestManifest(releaseChannel, outManifest)` and `reportUpdateStatus(...)`. No Firebase orchestration is implemented in Phase 17; future implementations must enforce TLS certificate verification and reuse `FirmwareUpdateManager` + ECDSA P-256 verification.
