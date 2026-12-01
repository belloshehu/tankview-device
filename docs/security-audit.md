# TankView 2.0 Security Audit Logging

## 1. Audited Security Events (`SecurityAuditService`)
`SecurityAuditService` (`lib/Authentication/SecurityAuditService.h`) maintains a bounded `32`-entry ring buffer (`AUTH_AUDIT_CAPACITY = 32`) capturing all 16 required security event types:
1. `INITIAL_ADMIN_SETUP`
2. `LOGIN_SUCCESS`
3. `LOGIN_FAILED`
4. `RATE_LIMITED`
5. `LOGOUT`
6. `SESSION_REVOKED`
7. `PASSWORD_CHANGED`
8. `PASSWORD_RECOVERY`
9. `USER_CREATED`
10. `USER_DELETED`
11. `ROLE_CHANGED`
12. `UNAUTHORIZED_API`
13. `UNAUTHORIZED_WS`
14. `PHYSICAL_AUTH`
15. `OWNERSHIP_TRANSFER`
16. `CREDENTIAL_CORRUPTION`

## 2. Strict Zero-Secret Policy
Every `SecurityAuditRecord` stores `eventId`, `type`, `userId`, `bootId`, `monotonicMs`, `wallEpochSec` (`0` when unsynced), `timeValidity`, `sourceInterface`, `success`, and a short sanitized `detail[48]`. Passwords, PBKDF2 hashes, salts, session tokens, CSRF tokens, WS tickets, and GLCD physical challenge codes are **NEVER** written to audit records or Serial diagnostics.

## 3. Anti-Flood Rate Limiting
Repetitive non-critical failure events (`LOGIN_FAILED`, `RATE_LIMITED`, `UNAUTHORIZED_API`, `UNAUTHORIZED_WS`) occurring consecutively within a short window are rate-limited (`suppressedByRateLimit` counter incremented) so brute-force attacks cannot evict high-value administrative/recovery audit events or cause flash wear. High-value events (`INITIAL_ADMIN_SETUP`, `PASSWORD_RECOVERY`, `OWNERSHIP_TRANSFER`, `CREDENTIAL_CORRUPTION`, `USER_CREATED`, `USER_DELETED`, `ROLE_CHANGED`, `PHYSICAL_AUTH` success) bypass the audit flood suppressor.

## 4. Access Control
Audit records are readable via `GET /api/v1/security/audit` strictly by roles holding `PERM_SECURITY_AUDIT_READ` (`ADMINISTRATOR` only).
