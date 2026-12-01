# TankView 2.0 — Routing & Role-Based Navigation

**Implementations:** [router.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/app/router.ts), [DashboardLayout.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/layouts/DashboardLayout.tsx), [App.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/app/App.tsx)

---

## 1. Hash-Based Routing Rationale (`DEC-FE-02`)

TankView uses zero-dependency hash routing (`#/overview`, `#/pump`, `#/settings/users`, etc.) rather than HTML5 History pushState so that deep-link refreshes and bookmarks always resolve to `/` (`/www/index.html.gz`) on the ESP32 `StaticFileServer` without adding SPA rewrite complexity or risking route collisions with `/api/v1/*` and `/ws/v1`.

---

## 2. Protected Routing & Role-Based Navigation Flow

```mermaid
flowchart TD
    Req["Hash URL Change\n(e.g. #/diagnostics)"] --> CheckSetup{"authState == SETUP_REQUIRED?"}
    CheckSetup -->|Yes| Setup["Force /setup\n(AuthLayout)"]
    CheckSetup -->|No| CheckAuth{"authState == AUTHENTICATED?"}
    CheckAuth -->|No| CheckRec{"Requested == /recovery?"}
    CheckRec -->|Yes| Rec["Render /recovery\n(AuthLayout)"]
    CheckRec -->|No| Login["Force /login\n(AuthLayout)"]
    CheckAuth -->|Yes| Match{"Route exists in ROUTES?"}
    Match -->|No| NF["Render NotFoundPage\n(DashboardLayout)"]
    Match -->|Yes| Perm{"User has any required\nPhase 10 permission?"}
    Perm -->|No| Denied["Render AccessDeniedPage\n(Never exposes protected content)"]
    Perm -->|Yes| Render["Render Target View\n(DashboardLayout)"]
```

---

## 3. Route & Permission Matrix (18 Routes)

| Hash Path | View | Required Permission (Any) |
|---|---|---|
| `#/login` | `LoginPage` | Public (redirects to `#/overview` if authenticated) |
| `#/setup` | `SetupPage` | Public when `SETUP_REQUIRED` |
| `#/recovery` | `RecoveryPage` | Public (offline GLCD challenge) |
| `#/overview` | `OverviewPage` | `DEVICE_READ` |
| `#/monitoring` | `MonitoringPage` | `SENSOR_READ` |
| `#/pump` | `PumpPage` | `PUMP_READ` (control buttons gated by `PUMP_START` / `PUMP_MODE_CHANGE`) |
| `#/analytics` | `AnalyticsPage` | `HISTORY_READ`, `STATISTICS_READ` |
| `#/predictions` | `PredictionsPage` | `PREDICTION_READ` |
| `#/safety` | `SafetyPage` | `SAFETY_READ` |
| `#/settings` | `SettingsHubPage` | `SENSOR_CONFIGURE`, `SENSOR_CALIBRATE`, `PUMP_CONFIGURE`, `NETWORK_CONFIGURE`, `USER_MANAGE` |
| `#/settings/sensors` | Sensor Configuration | `SENSOR_CONFIGURE` |
| `#/settings/calibration` | Sensor Calibration | `SENSOR_CALIBRATE` |
| `#/settings/tank` | Tank Geometry | `SENSOR_CONFIGURE`, `PUMP_CONFIGURE` |
| `#/settings/connectivity` | Wi-Fi & Network | `NETWORK_CONFIGURE` |
| `#/settings/users` | User Management | `USER_MANAGE` |
| `#/diagnostics` | `DiagnosticsPage` | `SYSTEM_DIAGNOSTICS` |
| `#/preferences` | `PreferencesPage` | Any authenticated user |
| `#/access-denied` | `AccessDeniedPage` | Any authenticated user |

> **Security Rule**: Client-side route guards and navigation hiding are UX conveniences only. Every protected REST API and WebSocket topic is authoritatively enforced server-side by ESP32 `AuthorizationManager` (Phase 10).
