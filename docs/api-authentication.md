# TankView 2.0 REST API Authentication

## 1. Authentication Channels
`LocalAuthProvider` (`lib/Authentication/AuthenticationManager.cpp`) supports two strictly separated session channels for REST APIs:
1. **Browser Dashboard Channel (`authMode: "cookie"`, default)**:
   - Server issues `Set-Cookie: tv_session=<64-hex>; HttpOnly; SameSite=Strict; Path=/; Secure` (when HTTPS active).
   - Client sends cookie automatically; every state-changing method (`POST`, `PUT`, `PATCH`, `DELETE`) MUST include `X-CSRF-Token` matching the session's bound CSRF token AND a trusted local `Origin`.
2. **API / Mobile / Automation Channel (`authMode: "bearer"`)**:
   - Server returns `accessToken` once in the JSON login response (`Set-Cookie` is NOT emitted).
   - Client sends `Authorization: Bearer <64-hex>`. Because bearer headers are not ambient browser state, cookie CSRF does not apply.

## 2. Strict Channel Isolation
- Presenting a cookie-issued token inside `Authorization: Bearer` fails with `401`.
- Presenting a bearer-issued token inside `Cookie: tv_session=...` fails with `401`.

## 3. Transport Gate (`DEC-SEC-01`)
- In production (`allowIsolatedMockHttp = false`), all authentication endpoints (`POST /auth/setup`, `POST /auth/login`, `POST /auth/recovery`, `POST /auth/ownership-transfer`) and every protected `/api/v1/*` route return **`503 TRANSPORT_SECURITY_REQUIRED`** unless per-device TLS credentials are provisioned and active.
- Public non-sensitive discovery routes (`GET /device`, `/capabilities`, `/status`, `/auth/status`, `/auth/setup/status`) remain available so operators and dashboards can inspect setup and TLS provisioning status.
