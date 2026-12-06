# TankView 2.0 Local Authentication & Access Control Threat Model

## 1. Assets & Trust Boundaries
```mermaid
flowchart LR
    subgraph Untrusted["Untrusted Local LAN / Wi-Fi Adversary"]
        Attacker["LAN Client / Rogue Browser Tab /<br/>Brute-Force Script"]
    end
    subgraph Core0Boundary["Core 0 Security Perimeter"]
        TLS["TransportSecurityManager<br/>(HTTPS/WSS Fail-Closed)"]
        RL["LoginRateLimiter + ApiRateLimiter"]
        Auth["PBKDF2 + SessionManager + CSRF + RBAC"]
        Aud["SecurityAuditService"]
    end
    subgraph PhysicalBoundary["Physical Chassis Boundary"]
        GLCD["ST7567 GLCD + SW1/SW2<br/>(Physical Presence Proof)"]
    end
    subgraph SafetyCore["Core 1 Safety-Critical Domain"]
        GW["CommandGateway<br/>(Session Revalidation)"]
        Safe["SafetyManager + PumpController<br/>(GPIO25 Relay Locked OFF)"]
    end

    Attacker --> TLS --> RL --> Auth --> GW --> Safe
    GLCD --> Auth
    Auth --> Aud
```

## 2. STRIDE Threat Matrix & Implemented Mitigations

| Threat | Attack Scenario | Mitigation Implemented in Phase 10 | Residual Risk / Future Phase |
|---|---|---|---|
| **Spoofing** | Credential stuffing, username enumeration, default admin login | No default password; NIST 15–64 char policy; PBKDF2-HMAC-SHA256 (`50,000` iter, 128-bit salt); dummy PBKDF2 on unknown user; generic `401 AUTH_INVALID_CREDENTIALS`; progressive `15..300 s` cooldown. | On-chip PBKDF2 wall-clock latency to be tuned on bench silicon (Phase 18). |
| **Tampering** | Cross-site request forgery from malicious browser tab | `HttpOnly; SameSite=Strict; Secure` cookie + strict local `Origin` check + constant-time session-bound `X-CSRF-Token`. | None on LAN browser path. |
| **Tampering (Flash)** | Corrupted NVS `tv_auth` to force virgin setup reset | Dual-slot A/B CRC32 + `auth_init` marker distinguishes `CSTORE_CORRUPTED` from `CSTORE_UNINITIALIZED`; corruption NEVER reopens unrestricted setup! | Physical JTAG/flash readout possible until Phase 17/20 NVS + Flash Encryption eFuses are explicitly approved & provisioned. |
| **Repudiation** | Disputed admin/operator actions or unauthorized attempts | 16-event redacted `SecurityAuditService` ring with monotonic + bootId timestamps & flood suppression. | Persistent flash audit archival planned for Phase 17 hardening. |
| **Information Disclosure** | Cleartext password sniffing on local Wi-Fi | `DEC-SEC-01` fail-closed `503 TRANSPORT_SECURITY_REQUIRED` when per-device TLS is unprovisioned; zero plaintext downgrade; zero secrets in logs/API/WS. | Per-device cert provisioning workflow & CA trust UX finalized in Phase 18/20. |
| **Denial of Service** | Memory exhaustion via fake usernames/IPs or concurrent PBKDF2 floods | Bounded 8-slot LRU `LoginRateLimiter`; bounded single-concurrency Core 0 `AuthWorker` queue (depth `4`, Priority `1`); Core 1 `ControlSafetyTask` (Priority `4`) completely isolated! | Hardware dual-core jitter under active TLS + PBKDF2 load to be measured in Phase 18. |
| **Elevation of Privilege** | `VIEWER` starting pump, `OPERATOR` deleting admin, stale command executing after logout, or `ADMIN` bypassing safety interlocks | Default-deny 4-role × 22-permission `AuthorizationManager`; last-admin protection; `CommandGateway::revalidatePendingAuthorizations()`; `WebSocketManager` live revocation disconnect; `SafetyManager` remains unbypassable by ANY role. | Physical hardware safety interlock verification in Phase 18. |


---

## Phase 17 Production Threat Assessment & Mitigations (2026-12-05)

| Threat Category | Priority | Phase 17 Mitigation Implemented | Residual Risk / Status |
|---|---|---|---|
| **Unauthorized Pump Control** | Critical | Single `PumpController`/`SafetyManager` authority, `GPIO25` locked OFF, `PERM_PUMP_*` RBAC + CSRF + strict Origin + TLS, `MaintenanceInhibit` during OTA/Recovery. | Physical relay commissioning deferred to Phase 18/20. |
| **Unauthorized Firmware Installation** | Critical | `PERM_FIRMWARE_UPDATE` + `PHYS_OP_FIRMWARE_UPDATE` GLCD challenge + ECDSA P-256 (`secp256r1`) + SHA-256 manifest/image binding + dev/prod key separation. ArduinoOTA disabled. | Hardware Secure Boot V2 disabled on dev silicon (requires ESP-IDF factory bootloader). |
| **Firmware Downgrade Attacks** | High | Monotonic software floor `tv_ota/min_sec` enforced by `FirmwareManifestValidator` (`AUDIT_FIRMWARE_DOWNGRADE_BLOCKED`). | Hardware eFuse anti-rollback disabled (zero eFuse writes). |
| **Credential Theft & Memory Leakage** | High | `CryptoRng::secureZero()` on HTTP `reqBodyBuf_`/`respBodyBuf_` after auth/user/network/security routes; volatile wipe in `CaptivePortal`; `ProductionLogger` redacts secrets. | Hardware Flash/NVS Encryption disabled on dev silicon. |
| **Local Network / Origin / CORS Attacks** | High | Strict host-end delimiter, single-label `.local`, validated RFC-1918 IPv4 literals, HTTPS-only Origin under TLS, HSTS header, real peer IP via `lwip_getpeername()` for rate limiting. | Self-signed local TLS certs require first-time trust on LAN browsers. |
| **Unauthorized BLE Pairing / Replay** | High | LESC+MITM 6-digit passkey inside GLCD window, BLE challenge nonce expiry & constant-time echo check, LESC auth decoupled from HTTP `tv_tls`. | BLE OTA intentionally deferred due to `~31 KiB` live heap. |
| **Unauthorized Ownership Transfer / Factory Reset** | High | `transferOwnership()` atomically replaces `username` + runs `onOwnershipTransferCleanup()` (BLE bonds, Wi-Fi, `ap_sec` rotation, `tv_tls`, `sync_seq`, cloud claim epoch); `FactoryResetManager` requires physical confirmation for sensitive scopes and preserves `tv_mfg` + active safety lockouts. | Physical access to PCB/UART remains unprotected until factory Release-mode Flash Encryption. |
| **Malformed API / DoS / Resource Exhaustion** | Medium | `HTTP_MAX_REQUEST_BODY_BYTES=2048 B` with `Connection: close` on `413`; OTA `2,048 B` streaming cap `<= 1,664 KiB`; `ResourceManager` rejects OTA below `24 KiB` heap / `16 KiB` block. | Live TLS handshake peak heap (`~40 KiB`) requires physical profiling in Phase 18. |
