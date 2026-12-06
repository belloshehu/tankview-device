# TankView 2.0 — Phase 17 Security Hardening

## 1. Hardening Measures Implemented in Phase 17

| Control Area | Implementation | Source Files |
|---|---|---|
| **Origin & CSRF Hardening** | Strict scheme (`https://` when TLS active), exact host-end delimiter check (`\0`, `:`, `/`), rejection of userinfo (`@`), backslashes, subdomain/prefix spoofing (`tankview-xxx.evil.com`), `.local` substring bypass (`evil.local.attacker.com`), and non-IP `192.168.evil.com` literals. | `lib/Authentication/CsrfProtection.cpp`, `lib/WebServer/SecurityMiddleware.cpp` |
| **Real Peer IP Rate Limiting** | Replaced socket-FD `"fd-%d"` placeholder with `lwip_getpeername()` IPv4 / IPv4-mapped IPv6 peer extraction so `LoginRateLimiter` and `RateLimiter` cannot be bypassed by reconnecting. | `lib/WebServer/Esp32HttpServerTransport.cpp` |
| **Heap Auth Buffer Zeroization** | Explicitly wipes `reqBodyBuf_` and `respBodyBuf_` via `CryptoRng::secureZero()` after `/api/v1/auth/*`, `/api/v1/users*`, `/api/v1/network/*`, and `/api/v1/security/*` requests. | `lib/WebServer/Esp32HttpServerTransport.cpp`, `lib/Provisioning/CaptivePortal.cpp` |
| **Transport Security & HSTS** | Emits `Strict-Transport-Security: max-age=31536000` when HTTPS is active, advertises `_https._tcp` on port `443` via mDNS under TLS, closes oversized (`413`) connections cleanly, and exposes honest `certFingerprintSha256` & TLS posture via `GET /api/v1/security/status`. | `lib/WebServer/Esp32HttpServerTransport.cpp`, `lib/WebServer/WebServerManager.cpp`, `lib/Authentication/TransportSecurityManager.cpp` |
| **BLE LESC & Replay Hardening** | Decoupled LESC+MITM BLE login from HTTP `tv_tls` (`authenticateCredentialsForBle`), enforced challenge nonce expiry & constant-time echo verification, and exposed OTA status opcodes (`0x76–0x78`) with zero new GATT characteristics. | `lib/Authentication/AuthenticationManager.cpp`, `lib/Ble/BleSecurityManager.cpp`, `lib/Ble/BleManager.cpp` |
| **RBAC & Physical Confirmation** | Added Administrator-only `PERM_FIRMWARE_UPDATE`, `PERM_FACTORY_RESET`, `PERM_RECOVERY_MANAGE` and GLCD single-use physical challenges `PHYS_OP_FIRMWARE_UPDATE` and `PHYS_OP_FACTORY_RESET`. | `lib/Authentication/AuthorizationManager.*`, `lib/Authentication/PhysicalAuthorizationService.h` |
| **Ownership Transfer Remediation** | Fixed `transferOwnership()` to atomically replace `username`, revoke all sessions, clear BLE bonds, wipe Wi-Fi STA credentials, rotate `tv_net/ap_sec`, clear `tv_tls`, and advance cloud claim epoch. | `lib/Authentication/AuthenticationManager.cpp`, `lib/Authentication/UserManager.cpp`, `src/main.cpp` |
| **Production Logging & Redaction** | Bounded 16-entry zero-heap `ProductionLogger` redacting `password=`, `token=`, `secret=`, `csrf=`, `key=`, `psk=`, `bearer ` tokens; suppresses 2 s debug telemetry and verbose stack dumps in `esp32dev_prod`. | `lib/Diagnostics/ProductionLogger.*`, `src/main.cpp` |

## 2. Remaining Transport & Hardware Security Limitations
- **Per-device TLS certificates** must be provisioned into NVS `tv_tls/{dev_cert,dev_key}` before authenticated HTTPS endpoints unlock (`DEC-SEC-01` fails closed with `503` otherwise).
- **Hardware Secure Boot V2, Flash Encryption, NVS Encryption, and eFuse Anti-Rollback** remain **disabled** on prebuilt Arduino-ESP32 firmware (zero eFuse writes). See `docs/secure-boot-feasibility.md` and `docs/flash-encryption-feasibility.md`.
- **Live SRAM constraint (`~31.4 KiB` free heap in `LOCAL_WEB`)**: TLS sessions require `~40 KiB` peak heap; concurrent TLS + BLE + WebSocket cannot run simultaneously on 0 B PSRAM silicon and is constrained via `OperatingProfile` and `ResourceManager`.
