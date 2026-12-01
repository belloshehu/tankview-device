# TankView 2.0 Transport Security Evaluation (`DEC-SEC-01`)

## 1. Verified ESP32-WROOM-32 HTTPS Capability
Verified directly in the installed Arduino-ESP32 `2.0.17` / ESP-IDF `v4.4.7` SDK:
- `CONFIG_ESP_HTTPS_SERVER_ENABLE = 1` (`<esp_https_server.h>` available)
- `CONFIG_HTTPD_WS_SUPPORT = 1` (WebSocket over HTTPS = WSS)
- `CONFIG_MBEDTLS_HARDWARE_SHA = 1`

## 2. Strict Fail-Closed No-Downgrade Policy
```mermaid
flowchart TD
    Boot["Boot: TransportSecurityManager::evaluateProvisioningStatus()"] --> Check{"Per-device cert & key<br/>present in NVS tv_tls?"}
    Check -- "Yes" --> StartTLS["Esp32HttpServerTransport:<br/>httpd_ssl_start() (<= 2 TLS sockets)"]
    StartTLS -- "Success" --> Active["TRANS_TLS_ACTIVE<br/>HTTPS + WSS + Secure Cookies<br/>All Auth & Protected Routes ENABLED"]
    StartTLS -- "Fail" --> Fail["TRANS_TLS_INIT_FAILED<br/>Sensitive Auth Routes -> 503"]
    Check -- "No (Production)" --> Unprov["TRANS_TLS_REQUIRED_UNPROVISIONED<br/>HTTP Public Discovery + Static ONLY<br/>All Auth/Login/Control Routes -> 503"]
```

## 3. Key Security Constraints
1. **Zero Universal Private Keys**: Firmware NEVER embeds a shared/universal TLS private key. Per-device certificates and keys MUST be provisioned uniquely per unit into NVS namespace `tv_tls` (`dev_cert`, `dev_key`).
2. **Zero Silent Plaintext Downgrade**: When TLS is unprovisioned or fails to initialize in production, `POST /api/v1/auth/login`, `POST /api/v1/auth/setup`, `POST /api/v1/auth/recovery`, all authenticated REST endpoints, and `/ws/v1` upgrades **fail closed with `503 TRANSPORT_SECURITY_REQUIRED`**.
3. **ESP32 DRAM Budget for TLS**: Each active mbedTLS server socket consumes `~40 KiB` DRAM. `Esp32HttpServerTransport` caps concurrent TLS sockets at **`TLS_MAX_CONCURRENT_SOCKETS = 2`** (`~80 KiB` peak) with `lru_purge_enable = true` so Core 0 TLS sessions cannot starve the `320 KiB` ESP32 DRAM budget.
4. **Isolated Test Exception**: `TRANS_MOCK_ISOLATED_TEST` (`allowIsolatedMockHttp = true`) is permitted **exclusively** inside host `[env:native]` unit tests and is hardcoded `false` in production `src/main.cpp`.
5. **Pending Phase 18 Hardware Verification**: Actual TLS handshake latency, peak heap watermark under 2 concurrent HTTPS+WSS clients, and local browser trust/certificate UX remain **unverified on physical ESP32 silicon** until Phase 18 bench testing.
