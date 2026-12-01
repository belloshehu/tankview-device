# TankView 2.0 — Frontend Security & Privacy Architecture

---

## 1. Security Controls Implemented in Phase 11

1. **Zero Credential Persistence in Browser Storage**:
   - Passwords are never saved, cached, or logged; password form fields clear immediately after successful submission.
   - Session authentication relies exclusively on Phase 10 `HttpOnly; SameSite=Strict` cookies managed by the ESP32 controller.
   - `X-CSRF-Token` is held strictly in ephemeral JavaScript memory (`authStore.csrfToken`) and wiped on logout or session expiry.
   - `localStorage` stores **only** `tv_theme_scheme` and `tv_time_format`.
2. **Strict Content-Security-Policy (`DEC-FE-03`)**:
   - `Esp32HttpServerTransport::handleStaticRequest` emits on every `text/html` response:
     - `Content-Security-Policy: default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; connect-src 'self' ws: wss:; object-src 'none'; base-uri 'self'; frame-ancestors 'none'`
     - `X-Frame-Options: DENY`
     - `Referrer-Policy: no-referrer`
     - `X-Content-Type-Options: nosniff`
   - Zero inline `<script>` tags exist in `dashboard/index.html` (pre-paint theme initialization uses `/theme-init.js`).
3. **Zero Auth Tokens in URLs**:
   - WebSocket connections (`/ws/v1`) and REST requests never place session IDs, passwords, or tokens in query strings or hash routes.
4. **Fail-Closed TLS Transport Handling (`DEC-SEC-01`)**:
   - If the ESP32 reports `authenticatedEndpointsPermitted: false` or returns `503 TRANSPORT_SECURITY_REQUIRED`, the dashboard transitions to `TRANSPORT_RESTRICTED`, disables login submission, and surfaces remediation guidance without weakening firmware security.
5. **Production Mock & Dev-Credential Elimination**:
   - `stripDevMocksPlugin` in `dashboard/vite.config.ts` removes all mock imports in production builds (`VITE_MOCK_MODE=false`), and `scripts/build_dashboard.mjs` fails the build if any filename or bundle content contains mock modules, dev passphrases, or external CDN URLs.
6. **No `dangerouslySetInnerHTML`**:
   - All telemetry values, fault codes, device names, and error messages are rendered strictly through Preact's escaped text nodes.
