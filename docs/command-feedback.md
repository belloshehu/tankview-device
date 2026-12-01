# TankView 2.0 — Asynchronous Command Execution Feedback

**Implementations:** `CommandStatus` in [PumpControls.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/components/controls/PumpControls.tsx), [commandStore.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/stores/commandStore.ts), [commandService.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/services/commandService.ts)

---

## 1. Tracked Command Lifecycle States

Every pump start, stop, operating mode change, fault acknowledgement, and fault lockout reset is tracked in a bounded 15-entry `commandStore` table (replacing the temporary `pending-*` placeholder cleanly with the authoritative `cmd-*` ID on `202 Accepted`):

| State | Meaning | Visual Tone |
|---|---|---|
| `RECEIVED` | Submitted by browser; awaiting ESP32 HTTP response | Info |
| `ACCEPTED` / `QUEUED` | Accepted by `CommandGateway`; queued for Core 1 vetting | Info |
| `EXECUTING` | Currently executing in `PumpController` / `SafetyManager` | Info |
| `COMPLETED` | Authoritatively completed on ESP32 | Success |
| `REJECTED` | Denied by `SafetyManager`, RBAC (`403`), validation (`422`), or revision conflict (`409`) | Danger |
| `EXPIRED` | Command expired before execution | Danger |
| `FAILED` | Local network error or `8000 ms` timeout (never auto-retried for start) | Danger |

## 2. Actionable Rejection Display

Normalized `AppError` messages surface concrete operator guidance for installation unverified, active safety lockout, sensor unavailable, calibration required, cooldown active, runtime limit exceeded, insufficient role permissions, expired session, configuration revision mismatch, and unavailable command queue.
