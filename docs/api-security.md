# TankView 2.0 API Security Overview

## 1. Defense-in-Depth Request Pipeline
Every incoming HTTP/HTTPS request passes through:
1. **Payload & Header Bounds**: `2,048 B` max JSON body (`413`), `128 B` max path, `application/json` content-type validation, non-finite JSON number rejection (`NaN`/`Infinity`).
2. **Per-Category Rate Limiting (`RateLimiter`)**: Separate bounded sliding-window buckets for general HTTP, config mutations, history queries, Wi-Fi scans, WebSocket connects/subscribes, and malformed requests (`429` + `Retry-After`).
3. **Transport Security Gate (`TransportSecurityManager`)**: In production, sensitive authenticated endpoints fail closed with `503 TRANSPORT_SECURITY_REQUIRED` unless per-device TLS credentials are active (`esp_https_server`).
4. **Authentication (`LocalAuthProvider`)**: Validates HttpOnly `tv_session` cookies, `Authorization: Bearer` tokens, or single-use `X-WS-Ticket` tickets against SHA-256 hashed RAM-only sessions.
5. **Origin & CSRF Validation (`CsrfProtection`)**: Rejects wildcard `*` / untrusted origins (`403 ORIGIN_REJECTED`) and requires valid session-bound `X-CSRF-Token` on all cookie-authenticated mutations (`403 CSRF_FAILED`).
6. **Granular RBAC (`AuthorizationManager`)**: Default-deny 4-role × 22-permission matrix (`403 PERMISSION_DENIED`).
7. **Safety Non-Bypass**: Even fully authenticated `ADMINISTRATOR` requests route through `CommandGateway` -> `SafetyManager` -> `PumpController`; no API request can ever bypass safety interlocks or physical relay locks.
