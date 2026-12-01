# TankView 2.0 — Frontend Authentication, Setup & Recovery

**Implementations:** [authService.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/services/authService.ts), [authStore.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/stores/authStore.ts), [LoginPage.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/pages/LoginPage.tsx), [SetupPage.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/pages/SetupPage.tsx), [RecoveryPage.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/pages/RecoveryPage.tsx)

---

## 1. Authentication Lifecycle & Redirect Flow

```mermaid
stateDiagram-v2
    [*] --> INITIALIZING
    INITIALIZING --> CONNECTION_UNAVAILABLE: Network error / timeout
    INITIALIZING --> TRANSPORT_RESTRICTED: authenticatedEndpointsPermitted == false (DEC-SEC-01)
    INITIALIZING --> SETUP_REQUIRED: setupRequired == true
    INITIALIZING --> AUTHENTICATED: Active HttpOnly cookie restored (/auth/session + /auth/me + /auth/csrf)
    INITIALIZING --> UNAUTHENTICATED: No valid session (401)

    SETUP_REQUIRED --> AUTHENTICATED: POST /api/v1/auth/setup + GLCD physical challenge
    UNAUTHENTICATED --> AUTHENTICATING: Submit LoginPage form
    AUTHENTICATING --> AUTHENTICATED: 200 OK (cookie + memory CSRF + permissions)
    AUTHENTICATING --> UNAUTHENTICATED: 401 Invalid credentials / 429 Rate limited
    AUTHENTICATING --> TRANSPORT_RESTRICTED: 503 TRANSPORT_SECURITY_REQUIRED

    AUTHENTICATED --> SESSION_EXPIRED: 401 / WS 1008/4401 (clears telemetry & WS)
    AUTHENTICATED --> UNAUTHENTICATED: POST /api/v1/auth/logout (clears telemetry & WS)
    SESSION_EXPIRED --> AUTHENTICATING: User re-authenticates
    CONNECTION_UNAVAILABLE --> INITIALIZING: User clicks Retry Connection
```

---

## 2. First-Time Administrator Setup & Offline Physical Recovery UX

```mermaid
flowchart LR
    Operator["Local Operator\n(at TankView Unit)"] --> GLCD["Controller GLCD Menu\nSecurity -> Physical Auth / Recovery"]
    GLCD --> Code["Controller displays 6-char\none-time challenge (180s TTL)"]
    Code --> Form["Browser SetupPage or RecoveryPage\nEnter Challenge + NIST 15–64 char Password"]
    Form --> API["POST /api/v1/auth/setup\nor POST /api/v1/auth/recovery"]
    API --> Verify{"ESP32 verifies physical\nwindow + challenge + policy"}
    Verify -->|Invalid / Expired| Err["403 PHYSICAL_AUTH_REQUIRED\n(No data changed)"]
    Verify -->|Valid Setup| Ready["Admin created\nSession opened -> #/overview"]
    Verify -->|Valid Recovery| Reset["Admin password replaced\nAll sessions revoked\nOperational data preserved -> #/login"]
```

---

## 3. Security Guarantees

- **Zero Default or Universal Credentials**: Login inputs are never prefilled; no factory bypass exists.
- **Fail-Closed TLS (`DEC-SEC-01`)**: When `/api/v1/auth/status` reports `authenticatedEndpointsPermitted: false` or any endpoint returns `503 TRANSPORT_SECURITY_REQUIRED`, the dashboard transitions to `TRANSPORT_RESTRICTED`, disables sign-in, and explains that local TLS provisioning is required.
- **NIST SP 800-63B Password Guidance**: Setup and recovery screens present length rules (`minPasswordLength`–`maxPasswordLength`, default `15–64` characters) above the password input and validate after user interaction/submit.
- **Complete Logout & Expiry Hygiene**: Logout or `SESSION_EXPIRED` immediately closes the WebSocket, wipes `telemetryStore`, `commandStore`, `currentUser`, and `csrfToken`, and prevents stale protected data from lingering on screen.
