# TankView 2.0 Physical Authorization & GLCD Challenge

## 1. Purpose (`DEC-SEC-03`)
Critical trust-root transitions—first-time administrator setup, offline password recovery, corrupted credential store recovery, and ownership transfer—MUST prove physical presence at the controller without relying on universal recovery PINs or cloud email resets.

## 2. Physical Authorization Flow
```mermaid
sequenceDiagram
    participant U as Physically Present Owner
    participant G as ST7567 GLCD + SW1/SW2
    participant P as PhysicalAuthorizationService
    participant A as AuthenticationManager / REST

    U->>G: Long-press SW1 -> Main Menu -> Security -> Select Operation
    G->>P: grantPhysicalAuthorization(expectedOp, 180 s)
    P->>P: Generate 6-char CSPRNG unambiguous alnum code
    G-->>U: Exclusive PHYSICAL_AUTH_PROMPT shows Op + CODE + countdown
    U->>A: POST /api/v1/auth/{setup|recovery|ownership-transfer} with physicalChallenge
    A->>P: consumeAuthorization(expectedOp, code)
    alt Op matches & TTL valid & Code matches (constant-time)
        P->>P: Zeroize & invalidate code immediately (single-use!)
        P-->>A: PVERIFY_OK
        A-->>U: 200 / 201 Success
    else Wrong op / Expired / >3 attempts / Replayed
        P-->>A: Reject (invalidate after 3 failures)
        A-->>U: 403 AUTH_PHYSICAL_AUTH_REQUIRED
    end
```

## 3. Security Properties
- **Operation-Bound**: A challenge generated for `INITIAL_ADMIN_SETUP` CANNOT authorize `PASSWORD_RECOVERY` or `OWNERSHIP_TRANSFER`.
- **Single-Use & Anti-Replay**: Consumed and zeroized immediately upon first valid use.
- **Bounded Lifetime & Attempts**: Expires automatically after `180 s` (`AUTH_PHYS_CHALLENGE_TTL_SEC`) or after `3` wrong attempts (`AUTH_PHYS_MAX_ATTEMPTS`).
- **Exclusive GLCD Visibility**: Displayed ONLY on `MenuView::PHYSICAL_AUTH_PROMPT`; NEVER logged to Serial, REST responses, WebSockets, or `SecurityAuditService`.
- **Safety Priority**: `CRITICAL_FAULT_ALERT` always supersedes Security menu screens on critical safety lockouts.
