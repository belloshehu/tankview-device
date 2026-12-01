# TankView 2.0 Offline Password Recovery & Ownership Transfer

## 1. Offline Administrator Password Recovery
TankView 2.0 operates 100% offline—if an owner forgets the administrator password, no email or cloud reset is required or possible.

### Recovery Procedure
1. Stand physically at the TankView 2.0 controller.
2. Navigate on the ST7567 GLCD (`SW1`/`SW2`): `Main Menu -> Security -> Pwd recovery`.
3. Note the single-use 6-character CSPRNG challenge displayed on `Physical Auth` (valid for `180 s`).
4. Submit `POST /api/v1/auth/recovery` over HTTPS with `{"physicalChallenge":"<6-char>","newPassword":"<15..64 char passphrase>"}`.

### Guaranteed Preservation & Security Outcomes
- Resets the primary `ADMINISTRATOR` password hash (or reconstructs the admin account if `CredentialStore` was `CSTORE_CORRUPTED`).
- Immediately **revokes ALL active sessions** and resets login rate-limit cooldowns.
- **Strictly preserves** sensor selections, sensor calibrations, tank geometry, historical `datafs` logs, learned predictive models, and **active `SafetyManager` critical safety lockouts**.
- Logs `AUDIT_PASSWORD_RECOVERY` without recording the new password or challenge code.

## 2. Clean Ownership Transfer
1. On GLCD: `Main Menu -> Security -> Transfer owner` (`PHYS_OP_OWNERSHIP_TRANSFER`).
2. Submit `POST /api/v1/auth/ownership-transfer` with `physicalChallenge`, `username`, `displayName`, and `newPassword`.
3. Deletes all prior non-admin and secondary admin accounts, rotates the primary owner credentials, revokes all active sessions, resets login throttles, and logs `AUDIT_OWNERSHIP_TRANSFER`—while preserving device hardware calibrations and active safety lockouts.
