# TankView 2.0 — Network & Provisioning Security Specification (Phase 8)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 8 Implemented (Honest Threat Model & Boundary Disclosure)  
**Primary Implementation**: `lib/Provisioning/ProvisioningSession.*`, `CaptivePortal.*`, `lib/NetworkCredentials/NetworkConfigStore.*`

---

## 1. Security Controls Enforced in Phase 8

| Security Control | Implementation | Verification |
|---|---|---|
| **No Open AP / No Universal Default Password** | Per-device unique 10-char WPA2-PSK provisioning password generated via hardware CSPRNG (`esp_fill_random()`) in NVS `tv_net/ap_sec` | `test_provisioning_and_captive_portal` |
| **Zero Secret Leakage** | Passwords and provisioning secrets are **never** printed to Serial, never stored in `NetworkTelemetrySnapshot` (verified byte-by-byte in unit test), never written to historical logs, never embedded in portal HTML or `/api/prov/status` JSON, and zeroed in RAM immediately after use | `test_network_safety_and_glcd`, `test_provisioning_and_captive_portal` |
| **GLCD-Only Active Credential Visibility** | The active WPA2 provisioning password is exposed strictly through `ProvisioningManager::getActiveApPasswordForGlcd()` and rendered **only** on `MenuView::PROVISIONING_ACTIVE` while a provisioning session is active — never on `HOME` or `CONNECTIVITY_STATUS` | `test_network_safety_and_glcd` |
| **Time-Limited Provisioning Window** | Auto-closes SoftAP & portal after `600 s` absolute or `300 s` inactivity; never leaves an indefinite provisioning AP running | `test_provisioning_and_captive_portal` |
| **No Auto-Fallback Unrestricted AP on Outage** | When valid STA credentials exist, failed reconnects use exponential backoff (halting on `AUTH_FAILED`) and require explicit local GLCD/button action to open provisioning AP | `test_wifi_manager_and_states` |
| **Token-Authorized & Rate-Limited Portal** | Per-session 64-bit CSPRNG hex token with constant-time compare + sliding `60 s` rate limit (`<= 10` submits/min) + strict SSID/WPA2 validation | `test_provisioning_and_captive_portal` |
| **Zero Pump Endpoints on Captive Portal** | `CaptivePortal::isAllowedEndpointPath()` allowlists only provisioning routes; rejects `/api/pump/*` and `/api/relay/*` | `test_provisioning_and_captive_portal` |
| **Device Identity ≠ Secret** | MAC-derived `TV-XXXXXX` / `tankview-xxxxxx` is strictly a public identifier, never an authentication credential or password derivation seed | `test_wifi_manager_and_states` |
| **Network Reset Cannot Clear Safety Lockout** | `resetNetworkConfiguration()` clears only `tv_net` — critical safety lockouts (`tv_safe`) and `GPIO25` safe-OFF remain latched | `test_network_safety_and_glcd` |

---

## 2. Explicit Limitations & Future Hardening Roadmap

TankView maintains strict honesty regarding Phase 8 security boundaries:

1. **Captive Portal Transport (Local HTTP on WPA2-Protected SoftAP)**:
   - Provisioning portal traffic runs over HTTP (`http://192.168.4.1`) inside a **WPA2-PSK encrypted local SoftAP** (`TankView-XXXXXX`, max `2` clients). Browsers reject self-signed TLS certificates on captive portals, breaking OS captive auto-detection. Link-layer confidentiality is therefore provided by the per-device unique WPA2-PSK key during the short provisioning window.
2. **Unencrypted NVS At Rest Until Phase 17/20**:
   - No ESP32 eFuses (Flash Encryption / NVS Encryption / Secure Boot) are burned in Phase 8 (`AGENTS.md` Rule 19). An attacker with physical SPI flash access could extract stored NVS credentials until ESP-IDF NVS Encryption + Flash Encryption are enabled in production manufacturing.
3. **Full RBAC / HTTPS / CSRF / Audit Logging**:
   - Deferred cleanly to **Phase 10 (Authentication and Authorization)** once **Phase 9 (Embedded REST API & WebSocket Server)** exposes operational APIs. Phase 8 exposes zero operational or pump-control APIs.
4. **No Direct Public Internet Exposure**:
   - TankView opens zero inbound ports to the public internet and makes only optional outbound UDP/123 SNTP queries when STA has a valid local IP.
