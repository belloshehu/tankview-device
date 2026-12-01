# TankView 2.0 — UI Component Library Reference

**Root:** `dashboard/src/components/ui/` (re-exported from [index.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/components/ui/index.ts))

---

## 1. Component Inventory (28 Primitives + Brand Emblem)

| Module | Components | Key Behavior & Accessibility |
|---|---|---|
| `brand/TankViewLogo.tsx` | `TankViewLogo` | Provisional inline SVG water-droplet emblem; zero network requests |
| `ui/Buttons.tsx` | `Button`, `IconButton` | `primary/secondary/outline/danger/ghost`, `aria-busy`, `40×40 px` minimum icon tap targets, required `aria-label` |
| `ui/Cards.tsx` | `Card`, `MetricCard`, `PageHeader` | Structured landmarks, `SourceIndicator` slot, responsive header actions |
| `ui/Forms.tsx` | `Input`, `PasswordInput`, `Select`, `Checkbox`, `Switch` | Post-interaction validation (`.tv-user-invalid` only after blur or submit), `aria-invalid`, `aria-describedby`, password visibility toggle with `aria-pressed`, `role="switch"` |
| `ui/Dialogs.tsx` | `Dialog`, `ConfirmationDialog` | Native `<dialog>` via `showModal()`, resets `returnValue = ''`, omits redundant `role="dialog"` / `aria-modal`, Escape & backdrop close, `ConfirmationDialog` puts `autoFocus` on safe `Cancel` |
| `ui/Feedback.tsx` | `Alert`, `ToastRegion`, `LoadingSpinner`, `Skeleton`, `EmptyState`, `ErrorState` | `role="alert"` / `role="status"` live regions, bounded toast queue (max 4), explicit retry callbacks |
| `ui/StatusIndicators.tsx` | `StatusIndicator`, `SourceIndicator`, `MeasurementValue`, `SensorStatus`, `PumpStatus`, `ConnectionIndicator` | Icon + label on every indicator (never color-only); `MeasurementValue` never renders `0` for `null`; `PumpStatus` separates commanded relay vs verified physical state |
| `ui/DataDisplay.tsx` | `DataTable`, `Pagination`, `NavigationItem`, `PermissionGuard` | Generic typed table with empty-state fallback & screen-reader caption, `aria-current="page"`, declarative RBAC gating |

---

## 2. Engineering Rules for Extending Components (Phases 12–13)

1. All interactive primitives MUST remain keyboard-operable (`Tab`, `Enter`, `Space`, `Escape`) with visible `:focus-visible` outlines.
2. Never add `role="dialog"` or `aria-modal="true"` to native `<dialog>` elements opened with `showModal()`.
3. Never display uncalibrated or `null` sensor readings as `0%` or `0 L`; always pass nullable values through `MeasurementValue`.
4. Always import Lucide icons individually (`import { Droplets } from 'lucide-preact'`) so Vite tree-shaking keeps the LittleFS bundle compact.
