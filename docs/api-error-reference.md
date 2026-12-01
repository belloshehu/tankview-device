# TankView 2.0 API Error Reference

All REST API errors return `{"success": false, "error": {"code": "...", "message": "...", "detail": "..."}, "meta": {...}}`.

| HTTP Status | Error Code | Meaning & Client Action |
|---|---|---|
| `400` | `MALFORMED_JSON` | Invalid JSON syntax or non-finite numeric value (`NaN`/`Infinity`). |
| `400` | `INVALID_CONTENT_TYPE` | Mutation request missing `Content-Type: application/json`. |
| `400` | `AUTH_WEAK_PASSWORD` | Password fails NIST SP 800-63B policy (`15–64` chars, non-common, no username/deviceId). |
| `400` | `AUTH_INVALID_INPUT` | Invalid username, role string, or missing required field. |
| `401` | `UNAUTHORIZED` / `AUTH_INVALID_CREDENTIALS` | Missing/expired/revoked session, or invalid credentials (identical code for unknown user vs wrong password). |
| `401` | `AUTH_SESSION_EXPIRED` / `AUTH_SESSION_REVOKED` | Session timed out or was explicitly revoked; re-authenticate. |
| `403` | `PERMISSION_DENIED` | Authenticated role lacks required granular permission (`detail` names permission). |
| `403` | `CSRF_FAILED` / `ORIGIN_REJECTED` | Cookie mutation missing valid `X-CSRF-Token` or sent from untrusted `Origin`. |
| `403` | `AUTH_PHYSICAL_AUTH_REQUIRED` | Operation requires an active, scoped 6-char GLCD physical authorization challenge. |
| `403` | `AUTH_ACCOUNT_DISABLED` / `AUTH_ACCOUNT_EXPIRED` | User account is disabled or temporary `SERVICE_TECHNICIAN` grant expired. |
| `404` | `ENDPOINT_NOT_FOUND` / `USER_NOT_FOUND` | Unknown `/api/v1` route, command ID, fault ID, or user ID. |
| `405` | `METHOD_NOT_ALLOWED` | HTTP verb not allowed on this route. |
| `409` | `CONFIG_REVISION_CONFLICT` | Optimistic concurrency check failed; re-fetch `GET /api/v1/config`. |
| `409` | `DUPLICATE_COMMAND` | Duplicate `clientCommandId` submitted within 60 s dedup window. |
| `409` | `AUTH_ALREADY_INITIALIZED` | `POST /api/v1/auth/setup` attempted on an already-configured controller. |
| `409` | `AUTH_LAST_ADMIN_PROTECTED` | Attempted to delete, disable, or demote the last active `ADMINISTRATOR`. |
| `409` | `AUTH_DUPLICATE_USERNAME` / `AUTH_USER_LIMIT_REACHED` | Username already exists or 8-user account ceiling reached. |
| `413` | `PAYLOAD_TOO_LARGE` | Request body exceeded `2,048` bytes. |
| `422` | `INVALID_FIELD_TYPE` / `COMMAND_EXPIRED` | Field type/range validation failure or pre-expired command. |
| `429` | `RATE_LIMITED` / `AUTH_RATE_LIMITED` | API or login throttle active; honor `Retry-After` header seconds. |
| `503` | `TRANSPORT_SECURITY_REQUIRED` | Production TLS/HTTPS unprovisioned; sensitive authenticated endpoints fail closed (no plaintext downgrade!). |
| `503` | `AUTH_SETUP_REQUIRED` | Initial administrator setup has not yet been completed. |
| `503` | `AUTH_CREDENTIAL_STORAGE_ERROR` | Credential store CRC corruption detected; physical recovery required. |
| `503` | `COMMAND_QUEUE_FULL` / `AUTH_WORKER_BUSY` | Bounded queue temporarily full; retry with backoff. |
