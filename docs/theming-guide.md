# TankView 2.0 — Theming Guide (Light, Dark & System)

**Implementation:** [tokens.css](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/styles/tokens.css), [theme-init.js](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/public/theme-init.js), [preferencesStore.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/stores/preferencesStore.ts), [PreferencesPage.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/pages/PreferencesPage.tsx)

---

## 1. Three-State Theme Model

TankView supports three explicit theme preferences:

| Preference | Storage Value (`localStorage['tv_theme_scheme']`) | `<meta name="color-scheme">` | Behavior |
|---|---|---|---|
| `system` (default) | *(key removed)* | `light dark` | Follows OS `prefers-color-scheme` live |
| `light` | `'light'` | `light` | Forces light palette & native light form controls |
| `dark` | `'dark'` | `dark` | Forces dark palette & native dark form controls |

- **Header Comfort Toggle**: The top bar exposes a two-state sun/moon `IconButton` that immediately switches from the currently resolved appearance to the opposite explicit theme.
- **Preferences Three-State Selector**: `#/preferences` exposes an accessible radio group (`System (Currently Light/Dark)`, `Light`, `Dark`) so users can revert to OS-following mode at any time.

---

## 2. Zero-FOUC Pre-Paint Synchronization & Strict CSP Compatibility

To prevent a Flash of Unstyled / Wrong-Theme Content (FOUC) **without** violating strict CSP (`script-src 'self'`, zero `'unsafe-inline'` scripts):

1. `dashboard/index.html` declares `<meta name="color-scheme" content="light dark">` in `<head>`.
2. Immediately afterward, `<script src="/theme-init.js"></script>` executes synchronously before CSS/body paint, reading `localStorage.getItem('tv_theme_scheme')` and updating `<meta name="color-scheme">` before the first frame renders.
3. `tokens.css` pairs `@media (prefers-color-scheme: dark)` with `:root:has(> head > meta[name="color-scheme"][content="dark"])` and `:root:has(> head > meta[name="color-scheme"][content="light"])`, keeping native browser controls (`<select>`, scrollbars, `<dialog>` backdrop) synchronized with TankView CSS custom properties.

---

## 3. Cross-Tab Synchronization & Motion Accessibility

- `initPreferencesListeners()` subscribes to `window.matchMedia('(prefers-color-scheme: dark)')` and `window.addEventListener('storage', ...)` so changing the theme in one browser tab updates all other open TankView tabs instantaneously.
- `app.css` includes `@media (prefers-reduced-motion: reduce)` rules to suppress non-essential transitions and animations for motion-sensitive operators.
- **Privacy Guarantee**: `localStorage` stores **only** non-sensitive display settings (`tv_theme_scheme`, `tv_time_format`). No passwords, session tokens, or CSRF tokens are ever written to `localStorage`.
