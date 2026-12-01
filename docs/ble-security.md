# TankView 2.0 — BLE Security & Dual-Layer Authorization (Phase 15)

## 1. Dual-Layer Defense-in-Depth Model

TankView 2.0 **never** treats BLE connection or bonding alone as authorization for pump control, configuration, or Wi-Fi credentials:

1. **Layer 1 — Transport Security (Bluetooth Link)**:
   - Configured in `NimBleTransport`: `BLE_HS_IO_DISPLAY_ONLY` + `setSecurityAuth(bonding=true, mitm=true, sc=true)` (**LE Secure Connections + MITM 6-digit Passkey**).
   - Sensitive characteristics (`CHR_SUB_CONTROL`, `CHR_CONTROL_RX`, `CHR_HISTORY_CTRL`, `CHR_SECURITY_RX`) enforce `WRITE_ENC | WRITE_AUTHEN` at the GATT stack level.
   - `BleSecurityManager::onLinkEncrypted()` explicitly rejects unauthenticated/non-SC (`Just Works`) links with `ERR_LINK_NOT_ENCRYPTED` and disconnects.
2. **Layer 2 — Physical Pairing Gate & Application RBAC Session**:
   - New device pairing requires an active deliberate GLCD physical pairing window (`PhysicalAuthorizationService::PHYS_OP_BLE_PAIRING`, default `120 s` TTL, auto-closed immediately after pairing or timeout).
   - Even after bonding/encryption, the mobile client must authenticate with a local user account (`MSG_AUTH_LOGIN_REQ`) verified via `AuthenticationManager` (PBKDF2-HMAC-SHA256 + `LoginRateLimiter` + `SecurityAuditService`), receiving a monotonic connection-bound BLE session (`30 min` TTL, works 100% offline without NTP).
   - Browser cookies are never reused as BLE tokens; plaintext password buffers are immediately cleared via `CryptoRng::secureZero()`.
   - Existing roles (`ADMINISTRATOR`, `OPERATOR`, `VIEWER`, `SERVICE_TECHNICIAN`) and all 22 `AuthorizationManager` permissions apply identically to BLE and REST/WebSocket.

## 2. Security Capabilities & Documented Limitations

- **Verified in Automated Native Tests (`test_ble_security_and_bonds`)**: Unencrypted writes, Just Works links, pairing outside physical window, unauthenticated bonded access, RBAC role separation, monotonic offline session expiry, bond-full protection, and authorized revocation.
- **Pending Physical Silicon Validation**: Physical Android/iOS LESC passkey pairing dialog interoperability and RF MITM negative testing require physical ESP32 hardware in Phase 18.
