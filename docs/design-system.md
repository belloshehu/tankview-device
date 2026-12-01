# TankView 2.0 — Design System Specification

**Product:** TankView 2.0 (Sightek Nigeria Limited)  
**Stylesheets:** [tokens.css](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/styles/tokens.css), [app.css](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/styles/app.css)

---

## 1. Visual Identity & Water-Inspired Semantic Palette

TankView 2.0 uses a calm, high-contrast industrial water-engineering palette designed for legibility in bright outdoor/utility rooms (Light theme) and dim pump-room/night conditions (Dark theme).

| Token | Light Mode | Dark Mode | Purpose |
|---|---|---|---|
| `--tv-bg` | `#f4f7fa` | `#0b1220` | Application canvas |
| `--tv-surface` | `#ffffff` | `#111a2c` | Primary cards, header, sidebar, modals |
| `--tv-surface-subtle` | `#edf2f7` | `#182338` | Secondary containers, table headers, skeletons |
| `--tv-text` | `#0f172a` | `#f1f5f9` | Primary headings and metric readouts |
| `--tv-text-secondary` | `#334155` | `#cbd5e1` | Body prose and metadata |
| `--tv-text-muted` | `#64748b` | `#94a3b8` | Labels, units, timestamps |
| `--tv-primary` | `#0284c7` | `#38bdf8` | Primary water brand actions, active nav, measured level |
| `--tv-success` | `#059669` | `#34d399` | Healthy sensors, live connection, verified normal safety |
| `--tv-warning` | `#d97706` | `#fbbf24` | Degraded sensors, stale telemetry, cooldown, advisory notices |
| `--tv-danger` | `#dc2626` | `#f87171` | Safety lockout, critical faults, emergency stop, rejected commands |
| `--tv-estimated` | `#7c3aed` | `#a78bfa` | Predictive / virtual / advisory values (distinct from measured blue/green) |

---

## 2. Typography & System Font Stack

To maintain **100% offline autonomy** and avoid bloating the `448 KiB` `webui` LittleFS partition with webfont binaries, TankView uses native OS sans-serif and monospace stacks:

- **UI Sans**: `system-ui, -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif`
- **Technical / Monospace** (Device IDs, fault codes, IP addresses, command IDs): `ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace`

---

## 3. Domain Visual Conventions

1. **Measured vs. Estimated vs. Simulated vs. Unknown**:
   - Every quantitative telemetry panel carries a `SourceIndicator` badge with **both an icon and text label** (`Measured`, `Estimated`, `Simulated`, `Unknown`), never color alone.
   - Estimated tank fill overlays use dashed borders (`stroke-dasharray`) and the `--tv-estimated` violet token so operators never mistake advisory predictions for physical measurements.
2. **Float Switch Honesty**:
   - When `primarySensor === 'FLOAT_SWITCH'`, the dashboard displays discrete threshold language (`Threshold Reached (Full)` / `Below Threshold` / `Unknown`) and explicitly notes that continuous percentage and liter metrics are not invented.
3. **Pump State Honesty**:
   - `PumpStatus` always renders `FSM State`, `Operating Mode`, `Commanded Relay State`, and `Verified Physical Pump State` as distinct readouts, plus an explicit notice whenever bench safety holds physical relay activation locked OFF.

---

## 4. Layout Grid & Spacing Scale

- **Mobile (`< 640px`)**: Single-column cards, collapsible native `<dialog>` navigation drawer, minimum `40×40 px` tap targets.
- **Tablet (`640px – 1023px`)**: Two-column KPI grids, drawer navigation, compact header.
- **Desktop (`>= 1024px`)**: Persistent collapsible sidebar (`256 px` expanded / `72 px` collapsed), 4-column KPI row, 12-column overview detail layout, `max-w-7xl` content container.
