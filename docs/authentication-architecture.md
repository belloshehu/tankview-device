# TankView 2.0 Authentication Architecture

## 1. Offline-First Local Identity Model
TankView 2.0 authenticates users **100% locally on the ESP32** (`lib/Authentication/`) with zero dependency on Firebase, internet connectivity, external OAuth providers, or cloud servers. Local Core 1 sensing, safety interlocks, pump emergency stop, and physical GLCD indicators operate completely independently of authentication or Wi-Fi availability.

## 2. Component Architecture
```mermaid
flowchart TB
    subgraph Core0["Core 0 — Network, WebServer & AuthWorker"]
        HTTP["Esp32HttpServerTransport<br/>(esp_https_server / HTTP discovery)"]
        API["ApiRouter & ApiAuthRoutes"]
        WS["WebSocketManager (/ws/v1)"]
        PROV["LocalAuthProvider (IAuthProvider)"]
        AM["AuthenticationManager"]
        AW["AuthWorker Task (Prio 1, 4 KiB)<br/>Serialized PBKDF2 Queue (depth 4)"]
        UM["UserManager (<= 8 users)"]
        SM["SessionManager (<= 8 RAM sessions)"]
        RBAC["AuthorizationManager (4 roles x 22 perms)"]
        RL["LoginRateLimiter (8 acct + 8 IP LRU)"]
        CSRF["CsrfProtection"]
        PA["PhysicalAuthorizationService (6-char GLCD)"]
        AUD["SecurityAuditService (32-event ring)"]
        TLS["TransportSecurityManager (NVS tv_tls)"]
        CS["CredentialStore (Dual-Slot A/B CRC32)"]
    end

    subgraph Core1["Core 1 — Deterministic Real-Time Safety"]
        GW["CommandGateway<br/>(Pre-Exec Session Revalidation)"]
        SAFE["SafetyManager & PumpController<br/>(GPIO25 Locked OFF)"]
    end

    HTTP --> API & WS
    API & WS --> PROV --> AM
    API --> RBAC & CSRF & TLS
    AM --> AW & UM & SM & RL & PA & AUD & TLS
    UM --> CS
    API --> GW --> SAFE
```

## 3. Authentication Request Flow
```mermaid
sequenceDiagram
    participant C as Client (Browser/API)
    participant T as TransportSecurityManager
    participant A as ApiAuthRoutes / AuthMgr
    participant R as LoginRateLimiter
    participant H as PasswordHasher (PBKDF2)
    participant S as SessionManager
    participant D as SecurityAuditService

    C->>A: POST /api/v1/auth/login (username, password)
    A->>T: areAuthenticatedEndpointsPermitted()?
    alt TLS unprovisioned in production
        T-->>C: 503 TRANSPORT_SECURITY_REQUIRED
    else TLS active (or isolated host test)
        A->>R: checkAllowed(username, clientIp)
        alt Throttled
            R-->>C: 429 AUTH_RATE_LIMITED + Retry-After
        else Allowed
            A->>H: Constant-time PBKDF2-HMAC-SHA256 verify<br/>(dummy verify on missing user!)
            alt Invalid credentials
                A->>R: recordFailure()
                A->>D: AUDIT_LOGIN_FAILED
                A-->>C: 401 AUTH_INVALID_CREDENTIALS (generic!)
            else Valid + Active
                A->>R: recordSuccess()
                A->>S: createSession() -> 256-bit token + CSRF
                A->>D: AUDIT_LOGIN_SUCCESS
                A-->>C: 200 OK (Set-Cookie HttpOnly/SameSite=Strict/Secure or Bearer)
            end
        end
    end
```

## 4. Security Non-Negotiables
- **Zero Universal Passwords or Hidden Backdoors**: Virgin devices start `CSTORE_UNINITIALIZED` and require physical-presence first-time administrator setup.
- **Fail-Closed Corruption Handling**: Corrupted NVS `tv_auth` slots report `CSTORE_CORRUPTED` and NEVER reopen unrestricted setup.
- **No Plaintext Downgrade (`DEC-SEC-01`)**: Authenticated production endpoints fail closed (`503`) unless per-device TLS is active.
- **Zero Safety Bypass**: Authentication authorizes *requesting* an operation; `SafetyManager` remains the sole authority for pump energization.
