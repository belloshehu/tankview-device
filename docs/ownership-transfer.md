# TankView 2.0 — Ownership Transfer Workflow

## 1. Secure Transfer Procedure (`POST /api/v1/auth/ownership-transfer` + GLCD)
1. **Physical Confirmation**: Operator navigates on the physical GLCD (`Security → Transfer owner`), generating a single-use 6-character CSPRNG challenge (`PHYS_OP_OWNERSHIP_TRANSFER`, 180 s TTL, max 3 attempts).
2. **Account & Credential Replacement (`AuthenticationManager::transferOwnership`)**:
   - Consumes the physical challenge and validates the new owner's username and NIST 15–64 char passphrase (`PasswordPolicy`).
   - Revokes every active HTTP/WS/BLE session (`sessions_.revokeAllSessions()`).
   - Deletes all non-admin accounts and secondary administrators.
   - Atomically updates the primary administrator's **`username`** (`UserManager::updateUsername`), password hash (salted PBKDF2-HMAC-SHA256 `50,000` iter), and display name.
3. **Complete Previous-Owner Secret Wipe (`onOwnershipTransferCleanup` in `src/main.cpp`)**:
   - Clears all NimBLE BLE bonds (`gBleManager.clearAllTrustedDevices(true)`).
   - Erases Wi-Fi STA credentials (`gNetConfigStore.resetNetworkConfig()`) and rotates the per-device provisioning AP secret (`rotateDeviceApPassword()`).
   - Clears previous per-device TLS cert/key (`gTransportSec.clearTlsCredentials()`).
   - Increments `cloud.claimEpoch`, clears `cloudRegistrationId` (`gDeviceIdentity.clearCloudClaim(&gKvStore)`), and clears `tv_meta/sync_seq` to prepare for future Phase 19 cloud ownership reassignment (without implementing Firebase sync yet).
   - Resets custom hostname to default (`tankview-xxxxxx`) and logs `AUDIT_OWNERSHIP_TRANSFER`.
4. **Privacy & Safety**: Previous owner credentials, Wi-Fi secrets, BLE bonds, and TLS keys are never exposed to the new owner; active critical safety lockouts remain preserved.
