# TankView 2.0 — Settings Architecture & Configuration Synchronization (Phase 13)

## 1. Settings Hub & Sub-Routes

All configuration views live in a lazy-loaded Vite chunk (`SettingsPages`, `10.12 KiB` gzipped) gated by route-level RBAC permissions in [router.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/app/router.ts):
- `#/settings` — Role-gated Settings Hub displaying active `configurationRevision`
- `#/settings/sensors` — Primary & secondary sensor selection (`PUT /api/v1/sensors/selection`) with safe-switch confirmation
- `#/settings/calibration` — Guided Calibration Wizards (`CalibrationWizardsPage`, `3.32 KiB` gzipped)
- `#/settings/tank` — Tank Geometry configuration with live SVG cross-section & Horizontal Cylinder non-linear depth/volume preview
- `#/settings/pump` — Sensor-adapted pump thresholds and runtime/cooldown bounds (disables % thresholds on `FLOAT_SWITCH` installations)
- `#/settings/energy` — Motor rated power (kW preferred vs HP+efficiency), `NGN` default currency, and user-entered tariff
- `#/settings/connectivity` — Redacted Wi-Fi configuration, async scan, and confirmed reconnect
- `#/settings/users` — Local RBAC user CRUD (max 8 users, last-active-admin protection) + Redacted Security Audit Log
- `#/settings/storage` — LittleFS/NVS capacity diagnostics & Export-Only Sanitized Config Backup

## 2. Optimistic Concurrency (`configurationRevision`) & Conflict Handling

Every settings form uses [SettingsFormShell.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/components/forms/SettingsFormShell.tsx) to track dirty state, display `Rev #N`, attach `configurationRevision` on mutations, and recover gracefully from `HTTP 409 CONFIG_REVISION_CONFLICT`.

```mermaid
stateDiagram-v2
    [*] --> Loading
    Loading --> Clean : GET config (Rev #N)
    Clean --> Dirty : User edits field
    Dirty --> Clean : Reset
    Dirty --> Saving : Submit with configurationRevision=N
    Saving --> Clean : 200/202 Accepted (Rev #N+1)
    Saving --> Conflict409 : 409 CONFIG_REVISION_CONFLICT
    Saving --> ValidationError : 422 Invalid Bounds / Safety Policy
    Conflict409 --> Loading : Reload Latest From Controller
    ValidationError --> Dirty : User corrects field
```
