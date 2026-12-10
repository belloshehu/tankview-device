# TankView 2.0 — Credential Protection & Storage Encryption Audit

## 1. Credential Inventory & Protection Controls

| Credential / Secret | Storage Medium | Protection Mechanism | Never Exposed In |
|---|---|---|---|
| **Local User Passwords** | NVS `tv_auth/{auth_a,auth_b}` (dual-slot A/B + CRC32) | Salted PBKDF2-HMAC-SHA256 (`50,000` iter, 128-bit `esp_fill_random` salt, 256-bit hash). Zero plaintext stored. | Serial, WS, BLE, backup, Git, manifests |
| **Session & CSRF Tokens** | RAM-only (`SessionManager`, max 8 sessions) | 256-bit CSPRNG opaque token stored as SHA-256 hash; 128-bit CSRF token; `HttpOnly; SameSite=Strict; Secure` cookie; cleared on reboot. | NVS, LittleFS, Serial, WS, BLE, audit |
| **Wi-Fi STA Credentials** | NVS `tv_net/{net_a,net_b}` (dual-slot A/B + CRC32) | Redacted in API/telemetry (`hasStaCredentials` boolean only); `CaptivePortal` wipes stack buffer with volatile zeroization. | Serial, WS, BLE, backup, Git |
| **Provisioning AP Secret** | NVS `tv_net/ap_sec` (10-char CSPRNG + CRC32) | Unique per-device generated via `esp_fill_random`; rotated via `rotateDeviceApPassword()` on ownership transfer / full factory reset. | Firmware source, Git, REST API |
| **BLE Bonding Keys** | NVS `nimble_bond` (NimBLE 1.4.3, max 4 bonds) | LE Secure Connections + MITM 6-digit passkey inside 120 s GLCD physical pairing window; cleared on ownership transfer / factory reset. | Serial, REST, Git |
| **Device TLS Private Key** | NVS `tv_tls/dev_key` | Per-device provisioned only; never embedded in firmware; heap scratch buffers wiped via `CryptoRng::secureZero()` on stop/failure. | Firmware binary, Git, backup, API |
| **OTA Private Signing Key** | Strictly off-device (`.keys/` gitignored / HSM in prod) | Never embedded in firmware, never packaged in releases, never committed to Git. Only public ECDSA P-256 verify key ships in firmware. | Device flash, Git, release packages |
| **Future Cloud Credentials** | Reserved (Phase 19) | `DeviceIdentityInfo::cloud` tracks claim epoch & cert fingerprint only; MAC/serial are strictly NOT authentication secrets. | N/A in Phase 17 |

## 2. Honest Storage Encryption Status
- **NVS Encryption at Rest**: **DISABLED** (`isNvsEncryptionActive() == false`). Standard ESP32 NVS without burned Flash/NVS Encryption eFuses stores blobs in plaintext flash pages.
- **Flash Encryption at Rest**: **DISABLED** (`flashEncryptionEnabled == false`).
- **Cryptographic Randomness**: Uses ESP32 hardware TRNG (`esp_fill_random()`) via `CryptoRng` on target silicon (fail-closed when entropy unavailable).
- **Memory Hygiene**: Phase 17 enforces `CryptoRng::secureZero()` on HTTP `reqBodyBuf_` and `respBodyBuf_` after auth/user/network/security routes in `Esp32HttpServerTransport.cpp`.
