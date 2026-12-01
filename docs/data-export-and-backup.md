# TankView 2.0 — Historical Data Export & Sanitized Configuration Backup (Phase 13)

## 1. Bounded Historical Data Export

- **Endpoint**: `GET /api/v1/export/{sessions|levels|float-transitions|observations|faults}?format=csv|json&limit=1..20&cursor=N`
- **Authorization**: `PERM_HISTORY_READ` (rate-limited via `RL_HISTORY_QUERY`).
- **Memory & Core Safety**: Strictly enforces `1 <= limit <= 20` per request (oversized requests return `HTTP 422 INVALID_PAGE_LIMIT`) and streams from `histChunk_[5]` into the bounded static response buffer without heap allocation.
- **CSV Formula-Injection Neutralization**: Every text cell passes through `EnergyEstimator::sanitizeCsvCell`, which detects spreadsheet formula prefixes (`=`, `+`, `-`, `@`, `\t`, `\r`), prefixes a single quote (`'`), escapes embedded double quotes, strips CR/LF, and wraps RFC-4180 quotes (`"'=CMD..."`).
- **Zero Credentials**: Exports never contain Wi-Fi passwords, user password hashes, session tokens, recovery codes, or TLS private keys.

## 2. Export-Only Sanitized Configuration Backup (`DEC-P13-03`)

- **Endpoint**: `GET /api/v1/config/backup`
- **Authorization**: `ADMINISTRATOR` (`PERM_SECURITY_CONFIGURE`). Non-admin roles receive `HTTP 403`.
- **Redacted Schema (`v1.0.0`)**: Exports device metadata, active sensor selection, tank geometry, pump automation/runtime parameters, and energy/tariff settings while explicitly declaring `sanitized: true`, `importSupported: false`, and `excludedSecretCategories: ["wifi_passwords", "user_password_hashes", "session_tokens", "recovery_secrets", "tls_private_keys"]`.
- **Why Export-Only in Phase 13**: Per Section 42 and `DEC-P13-03`, transactional authenticated backup import/restore is deferred to **Phase 17 (Security Hardening)** so imported configuration bundles require cryptographic signature verification and can never bypass hardware commissioning or active safety lockouts.
- **Storage Protection**: Formatting LittleFS or deleting raw log files is intentionally disabled from the web dashboard.

```mermaid
flowchart LR
    Req["Authorized Browser Request"] --> Auth{"RBAC & Rate Limit"}
    Auth -- Denied --> Err403["403 / 429 Error"]
    Auth -- Allowed --> Kind{"Endpoint Type"}
    Kind -- "/export/*" --> Page["Validate limit <= 20"]
    Page --> SanCSV["sanitizeCsvCell() / JSON Paginator"]
    SanCSV --> DL1["Browser Local Download (Zero Secrets)"]
    Kind -- "/config/backup" --> Redact["Strip Wi-Fi, Hashes, Tokens, TLS Keys"]
    Redact --> DL2["Sanitized Backup JSON (importSupported=false)"]
```
