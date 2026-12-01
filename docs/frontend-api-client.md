# TankView 2.0 — Frontend REST API Client

**Implementation:** [apiClient.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/services/apiClient.ts), [commandService.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/services/commandService.ts), [api.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/types/api.ts)

---

## 1. Wire Contract Alignment

The REST client uses the native browser `fetch` API (`0 B` third-party HTTP client overhead) and speaks directly to the implemented Phase 9/10 `ApiRouter` JSON envelope:

- **Success**: `{ success: true, data: T, meta: { apiVersion, requestId, configRevision } }`
- **Error**: `{ success: false, error: { code, message, detail }, meta: { apiVersion, requestId, configRevision } }`
- **Credentials**: Always sends `credentials: 'same-origin'` so the `HttpOnly` session cookie is included automatically.
- **CSRF Protection**: Automatically attaches `X-CSRF-Token` (from memory-only `authStore.csrfToken`) on every non-`GET` request (`POST`, `PUT`, `PATCH`, `DELETE`).
- **Timeouts & Cancellation**: Enforces an `8000 ms` `AbortController` timeout per request and supports caller-supplied `AbortSignal`.
- **Configuration Tracking**: Updates `deviceStore.configRevision` automatically from `meta.configRevision`.

---

## 2. Normalized Error Taxonomy (13 Categories)

Every network, timeout, HTTP, or protocol failure is normalized into an `ApiClientError` carrying a typed `AppError`:

| Category | Trigger | UI Handling |
|---|---|---|
| `TRANSPORT_RESTRICTED` | `503` + `TRANSPORT_SECURITY_REQUIRED` | Triggers global `TRANSPORT_RESTRICTED` state & TLS notice |
| `UNAUTHORIZED` | `401` / `SESSION_EXPIRED` | Invalid credentials show inline error; expired session triggers global logout & redirect |
| `FORBIDDEN` | `403` (`FORBIDDEN`, `CSRF_INVALID`, `PHYSICAL_AUTH_REQUIRED`) | Clear permission / physical-auth / CSRF user message |
| `RATE_LIMITED` | `429` + `Retry-After` header | Displays server-supplied cooldown seconds |
| `SAFETY_DENIED` | `409` + `SAFETY_*` / `LOCKOUT` / `INTERLOCK` | Highlights safety rejection reason & required corrective action |
| `CONFIG_CONFLICT` | `409` (non-safety) | Prompts refresh against latest `configRevision` |
| `INVALID_REQUEST` | `400` / `422` | Field or parameter validation alert |
| `RESOURCE_UNAVAILABLE` | `404` / `503` | Unavailable resource or service message |
| `UNSUPPORTED_CAPABILITY` | `501` | Explains unsupported sensor/hardware capability |
| `SERVER_FAILURE` | `5xx` | Controller internal error message |
| `NETWORK_UNAVAILABLE` | `fetch` network rejection | Local Wi-Fi / controller unreachable banner |
| `TIMEOUT` | `AbortError` after `8000 ms` | Controller response timeout notice |
| `INVALID_RESPONSE` | Malformed / non-JSON body | Protocol error notice |

---

## 3. Asynchronous Command Safety (`commandService.ts`)

- All pump actions (`POST /api/v1/pump/start`, `POST /api/v1/pump/stop`, `PUT /api/v1/pump/mode`) enter `commandStore` in `PENDING` -> `QUEUED`/`ACCEPTED` -> `COMPLETED`/`REJECTED` states.
- **Never Optimistic**: The UI NEVER flips the pump indicator to `RUNNING` when a start button is clicked; it waits for controller telemetry or `command.result`.
- **Never Auto-Retried**: Failed or timed-out `pump/start` requests are NEVER retried automatically.
