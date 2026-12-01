# TankView 2.0 CSRF & Origin Protection

## 1. Threat Model & Defense
Because browser dashboards use `HttpOnly` session cookies (`tv_session`), an attacker webpage on another tab could attempt cross-site request forgery (CSRF) against local LAN IP `https://192.168.x.x/api/v1/pump/start`.

## 2. Multi-Layer CSRF Defense (`CsrfProtection`)
```mermaid
flowchart LR
    Req["Cookie-Auth Mutation<br/>(POST/PUT/PATCH/DELETE)"] --> O{"Origin / Referer<br/>matches local host / LAN / .local?"}
    O -- "No / wildcard / null" --> R1["403 ORIGIN_REJECTED"]
    O -- "Yes" --> T{"X-CSRF-Token matches<br/>session-bound CSPRNG secret?"}
    T -- "No / missing" --> R2["403 CSRF_FAILED"]
    T -- "Yes (constant-time)" --> OK["Proceed to RBAC & Handler"]
```
1. **`SameSite=Strict` Cookie Attribute**: Prevents browsers from sending `tv_session` on cross-site requests.
2. **Strict `Origin` Validation**: `SecurityMiddleware::isOriginAllowed()` and `CsrfProtection::isOriginTrusted()` reject `*`, `null`, and any non-local external origin (e.g. `https://evil.example`).
3. **Session-Bound CSPRNG CSRF Secret**: Every session generates a unique `128-bit` (`32-hex`) CSRF token returned on login and via `GET /api/v1/auth/csrf`, verified in constant time against `X-CSRF-Token`.
4. **Session Rotation**: Password change and re-login rotate the CSRF token along with the session token.
5. **Bearer Exemption**: `Authorization: Bearer` requests do not rely on ambient cookies and are exempt from cookie CSRF checks while still enforcing strict Origin checks when an Origin header is present.
