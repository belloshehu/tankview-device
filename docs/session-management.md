# TankView 2.0 Session Management

## 1. RAM-Only Bounded Sessions
`SessionManager` (`lib/Authentication/SessionManager.h`):
- Stores at most **`AUTH_MAX_SESSIONS = 8`** active sessions exclusively in RAM — **every session is wiped automatically upon device reboot** (zero persistent session tokens on flash).
- Tokens are `256-bit` (`32 B`) CSPRNG values (`esp_fill_random()`) encoded as 64-char hex, returned **once** on login/setup/password-change, and stored internally strictly as **SHA-256 hashes** (`tokenHash[32]`).

## 2. Session Lifecycle State Machine
```mermaid
stateDiagram-v2
    [*] --> SESS_ACTIVE: Login / Initial Setup
    SESS_ACTIVE --> SESS_ACTIVE: Valid REST Request (extends monotonic idle timer)
    SESS_ACTIVE --> SESS_EXPIRED_IDLE: Monotonic idle >= 30 min (WS heartbeats do NOT extend!)
    SESS_ACTIVE --> SESS_EXPIRED_ABSOLUTE: Monotonic age >= 8 h
    SESS_ACTIVE --> SESS_REVOKED: Logout / Admin Revoke / Role Change / Password Change
    SESS_ACTIVE --> SESS_INVALID_CRED_REV: credentialRevision mismatch
    SESS_ACTIVE --> SESS_INVALID_USER: Account Disabled / Expired / Deleted
    SESS_EXPIRED_IDLE --> [*]
    SESS_EXPIRED_ABSOLUTE --> [*]
    SESS_REVOKED --> [*]
    SESS_INVALID_CRED_REV --> [*]
    SESS_INVALID_USER --> [*]
```

## 3. Monotonic Clocks & Token Separation
- **NTP-Jump Immunity**: Both idle (`1,800 s` = 30 min) and absolute (`28,800 s` = 8 h) timeouts are tracked exclusively on `hal::IClock::millis()` (monotonic uptime). Wall-clock NTP jumps forward or backward NEVER prematurely expire or artificially extend sessions.
- **Method Separation**: Browser cookie sessions (`SESS_COOKIE_BROWSER`) cannot be replayed in `Authorization: Bearer` headers, and API bearer sessions (`SESS_BEARER_API`) cannot be replayed in `Cookie: tv_session=...`.
- **Browser Cookie Flags**: `HttpOnly; SameSite=Strict; Path=/` (plus `; Secure` whenever HTTPS is active).
- **Session Rotation**: Changing a user's password immediately increments `credentialRevision`, revokes all prior sessions for that user, and rotates the active session to a fresh token and CSRF secret.
- **Single-Use WebSocket Tickets**: `POST /api/v1/auth/ws-ticket` issues a `30 s`, single-use SHA-256-hashed ticket bound to the caller's session; replaying a consumed ticket fails with `401`.
