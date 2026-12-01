# TankView 2.0 — Frontend Application Architecture

**Product:** TankView 2.0 (Sightek Nigeria Limited)  
**Phase:** Phase 11 — Web Dashboard Foundation  
**Frontend Root:** `dashboard/`  
**Target Partition:** Isolated `webui` LittleFS partition (`448 KiB` @ `0x300000`)

---

## 1. Architectural Principles

1. **100% Offline Autonomy**: All HTML, CSS, JavaScript, SVG icons, and branding assets are compiled locally and served directly from the ESP32 `webui` LittleFS partition. Zero external CDNs, Google Fonts, cloud APIs, or telemetry scripts are referenced.
2. **Embedded Resource Discipline**: Built with **Preact 10**, **@preact/signals**, **TypeScript (`strict: true`)**, **Vite 6**, **Tailwind CSS v4**, and tree-shaken **lucide-preact** icons. Zero React compatibility layers (`preact/compat`), zero SSR/Node runtime on ESP32.
3. **Truthful Industrial Telemetry**: Never invents water percentages or liter volumes for factory-default binary float switches, never substitutes `0` for unknown measurements, always separates **Commanded Relay State** from **Verified Physical Pump State**, and visually distinguishes **Measured**, **Estimated (Advisory)**, **Simulated**, and **Unknown** sources.
4. **Defense-in-Depth Security**: Relies strictly on Phase 10 server-side authentication (`HttpOnly` cookie session), in-memory `X-CSRF-Token`, role-based permissions, strict CSP (`DEC-FE-03`), and fail-closed TLS (`DEC-SEC-01`).

---

## 2. Frontend Application Architecture

```mermaid
flowchart TD
    subgraph Browser["Client Browser (Mobile / Tablet / Desktop)"]
        Entry["src/main.tsx\nTheme Init + Hash Router"]
        App["src/app/App.tsx\nErrorBoundary + Auth Gate"]
        Router["src/app/router.ts\n18 Hash Routes + RBAC Guard"]

        subgraph Layouts["Responsive Shells"]
            AuthL["AuthLayout\nLogin / Setup / Recovery"]
            DashL["DashboardLayout\nDesktop Sidebar + Mobile Modal Drawer"]
        end

        subgraph Pages["Views"]
            AuthP["Login / Setup / Recovery"]
            OverP["OverviewPage\nKPIs + Static Tank Placeholder"]
            PumpP["PumpPage\nCommandGateway UI"]
            FeatP["Monitoring / Analytics / Predictions\nSafety / Settings / Diagnostics / Preferences"]
        end

        subgraph Stores["Isolated Preact Signals Stores"]
            AuthS["authStore\n(memory-only CSRF)"]
            TelS["telemetryStore\n(per-domain signals)"]
            ConnS["connectionStore\n(staleness + backoff)"]
            CmdS["commandStore\n(async command lifecycle)"]
            DevS["deviceStore + preferencesStore + toastStore"]
        end

        subgraph Services["Communication Layer"]
            ApiC["apiClient.ts\nFetch + Timeout + 13 Error Categories"]
            WsC["websocketService.ts\nSingle Shared /ws/v1 Client"]
            AuthSvc["authService.ts"]
            TelSvc["telemetryService.ts"]
            CmdSvc["commandService.ts"]
        end
    end

    Entry --> App
    App --> Router
    Router --> AuthL --> AuthP
    Router --> DashL --> OverP & PumpP & FeatP
    AuthP & OverP & PumpP & FeatP --> Stores
    AuthP & OverP & PumpP & FeatP --> Services
    Services --> Stores
```

---

## 3. Browser-to-ESP32 REST & WebSocket Communication

```mermaid
sequenceDiagram
    autonumber
    participant UI as Browser Dashboard
    participant HTTP as ESP32 Core 0<br/>WebServerManager
    participant AUTH as AuthenticationManager<br/>& AuthorizationManager
    participant GW as CommandGateway<br/>& TelemetryService
    participant CORE1 as ESP32 Core 1<br/>Safety / Sensor / Pump

    UI->>HTTP: GET / (Accept-Encoding: gzip)
    HTTP-->>UI: 200 OK (/www/index.html.gz + Strict CSP)
    UI->>HTTP: GET /api/v1/device/info, /auth/status, /auth/setup/status
    HTTP-->>UI: Public discovery envelopes (no secrets)

    UI->>HTTP: POST /api/v1/auth/login (cookie mode)
    HTTP->>AUTH: Verify PBKDF2-HMAC-SHA256 & rate limit
    AUTH-->>HTTP: Session cookie + CSRF token + permissions
    HTTP-->>UI: 200 OK (Set-Cookie: HttpOnly; SameSite=Strict)

    UI->>HTTP: GET /api/v1/sensors/status, /pump/status, /safety/status...
    HTTP->>GW: Read lock-free TelemetrySnapshot
    GW-->>HTTP: Latest Core 1 snapshot
    HTTP-->>UI: 200 OK JSON envelopes

    UI->>HTTP: Upgrade wss:///ws/v1 (cookie attached automatically)
    HTTP->>AUTH: Validate session & role topic permissions
    HTTP-->>UI: 101 Switching Protocols
    CORE1-->>GW: Periodic state snapshot update
    GW-->>UI: WS telemetry / event / command_result frames

    UI->>HTTP: POST /api/v1/pump/start (+ X-CSRF-Token)
    HTTP->>AUTH: Validate session + CSRF + PUMP_START
    HTTP->>GW: Queue asynchronous command
    GW->>CORE1: SafetyManager vets interlocks
    CORE1-->>GW: COMPLETED or SAFETY_REJECTED
    GW-->>UI: WS command.result + updated pump.status
```

---

## 4. Directory Layout

```text
dashboard/
├── index.html                  # Offline SPA shell (zero inline scripts)
├── public/theme-init.js        # Pre-paint theme sync script
├── src/
│   ├── app/                    # App root, ErrorBoundary, hash router
│   ├── components/
│   │   ├── brand/              # Provisional TankViewLogo SVG
│   │   ├── dev/                # Dev-only MockDevToolbar (stripped in prod)
│   │   └── ui/                 # 28 reusable accessible UI components
│   ├── i18n/                   # English string catalog (en.ts)
│   ├── layouts/                # AuthLayout & DashboardLayout
│   ├── mocks/                  # 12 deterministic offline scenarios (stripped in prod)
│   ├── pages/                  # Auth, Overview, Pump, Feature Foundations, Preferences, Status
│   ├── services/               # apiClient, authService, telemetryService, websocketService, commandService
│   ├── stores/                 # Fine-grained Preact Signals stores
│   ├── styles/                 # Design tokens (tokens.css) + Tailwind v4 styles (app.css)
│   ├── types/                  # Strict TS contracts aligned with docs/api/openapi.yaml
│   └── utils/                  # Honest measurement/time/NIST validation formatters
└── tests/                      # Vitest + @testing-library/preact suites
```
