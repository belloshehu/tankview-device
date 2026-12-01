# TankView 2.0 — Authorized Runtime Operating Profiles (Phase 14)

## 1. Profile Architecture

`ApplicationCoordinator` (`lib/ResourceManagement/ApplicationCoordinator.h/.cpp`) manages runtime operating profiles via `GET /api/v1/system/profile` and `PUT /api/v1/system/profile` (requiring `admin` role + CSRF token).

```mermaid
flowchart LR
    REQ["PUT /api/v1/system/profile<br/>(Admin + CSRF Required)"] --> CHECK{"Compiled &amp;<br/>Supported in Phase 15?"}
    CHECK -->|"STANDALONE / LOCAL_WEB / MOBILE"| APPLY["Apply Profile Safely<br/>(autoStartsPumpOnChange = false)"]
    CHECK -->|"CONNECTED / FULL"| REJECT["HTTP 501 PROFILE_UNAVAILABLE<br/>(Firebase Phase 19 / Bench Coexistence Pending)"]
    APPLY --> SAFE["Core 1 Safety &amp; Pump State<br/>Completely Preserved"]
```

## 2. Profile Matrix

| Profile | Phase Availability | Core 1 Control & GLCD | Local Wi-Fi + WebUI + WS | BLE (Phase 15) | Firebase (Phase 19) | API Response on `PUT` |
|---|---|---|---|---|---|---|
| `STANDALONE` | **Active (Phase 14+)** | Active | Disabled / Idle | Off | Off | `200 OK` |
| `LOCAL_WEB` | **Active (Default)** | Active | Active | Idle / Optional | Off | `200 OK` |
| `MOBILE` | **Active (Phase 15)** | Active | Off / Provisioning-Only | **Active (NimBLE)** | Off | **`200 OK`** |
| `CONNECTED` | Planned (Phase 19) | Active | Active | Off | Active | `501 PROFILE_UNAVAILABLE` |
| `FULL` | Provisional (Phase 18 Bench) | Active | Active | Active | Active | `501 PROFILE_UNAVAILABLE` |

## 3. Safety Rules on Profile Change

- Switching profiles **never** starts the pump (`autoStartsPumpOnChange` is strictly `false`).
- Active safety lockouts and fault latches persist unchanged across profile transitions.
- Unauthenticated, non-admin, or missing-CSRF requests are rejected with `401`/`403` before reaching `ApplicationCoordinator`.
