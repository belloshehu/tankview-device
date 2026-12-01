# TankView 2.0 User Management & Account Lifecycle

## 1. Bounded Local User Registry
`UserManager` (`lib/Authentication/UserManager.h`) manages at most **`AUTH_MAX_USERS = 8`** local user accounts stored in dual-slot A/B CRC32 binary records inside NVS namespace `tv_auth`.

### User Record Fields
- `userId` (monotonic unsigned integer, never reused within a registry)
- `username` (`3–23` chars: alphanumeric, `_`, `-`, `.`, compared case-insensitively for uniqueness)
- `displayName` (`<= 31` chars)
- `role` (`VIEWER`, `OPERATOR`, `ADMINISTRATOR`, `SERVICE_TECHNICIAN`)
- `status` (`ACTIVE`, `DISABLED`, `EXPIRED`)
- `passwordHash` (`PasswordHashRecord`: algorithm ID, schema version, iteration count, 128-bit salt, 256-bit derived key)
- `credentialRevision` (incremented on every password/role mutation to invalidate stale sessions & queued commands)
- `expiresEpochSec` / `expiresMonoMs` / `invalidateOnReboot` (enforces time-bounded `SERVICE_TECHNICIAN` grants)

## 2. First-Time Administrator Setup
```mermaid
stateDiagram-v2
    [*] --> CSTORE_UNINITIALIZED: Virgin Factory NVS
    [*] --> CSTORE_VALID: Valid Slot A/B CRC32
    [*] --> CSTORE_CORRUPTED: Corrupt Both Slots (auth_init=1)
    CSTORE_UNINITIALIZED --> CSTORE_VALID: GLCD Physical Auth + POST /auth/setup
    CSTORE_CORRUPTED --> CSTORE_VALID: GLCD Physical Corruption Recovery ONLY
    CSTORE_VALID --> CSTORE_VALID: Normal Admin CRUD & Password Rotation
```
- Setup is strictly **one-time and transactional**: once `initialSetupCompleted == true`, `POST /api/v1/auth/setup` returns `409 AUTH_ALREADY_INITIALIZED`.
- Corruption **never** transitions back to `CSTORE_UNINITIALIZED`.

## 3. Account Protection Rules
- **Last Active Administrator Protection**: Deleting, disabling (`DISABLED`), or demoting the last remaining active `ADMINISTRATOR` is rejected with `409 AUTH_LAST_ADMIN_PROTECTED`.
- **Immediate Session Revocation**: Role change, account disable, admin password reset, or user deletion immediately revokes all active sessions for that user and disconnects active WebSockets on the next tick.
- **Temporary Service Technician Grants**: `SERVICE_TECHNICIAN` accounts default to bounded monotonic expiration (`invalidateOnReboot = true`) and automatically transition to `ACCT_EXPIRED` upon device reboot.
