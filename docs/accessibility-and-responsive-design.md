# TankView 2.0 — Accessibility & Responsive Design Guide

---

## 1. Accessibility Compliance (WCAG 2.1 Level AA Target)

1. **Semantic Landmarks & Skip Navigation**:
   - `DashboardLayout` provides a keyboard-accessible `.skip-link` targeting `#main-content`, `<header>`, `<aside>`, `<nav aria-label="Primary navigation">`, and `<main id="main-content">`.
2. **Native Modal `<dialog>` & Drawer Patterns**:
   - `Dialog`, `ConfirmationDialog`, and the mobile navigation drawer (`#tv-mobile-drawer`) use native `<dialog>` opened via `showModal()`, providing built-in Escape dismissal, focus trapping, inert background, and top-layer stacking without redundant `role="dialog"` or `aria-modal="true"` attributes.
   - `ConfirmationDialog` places initial focus on the safe `Cancel` button.
   - The mobile drawer menu button exposes `aria-expanded` and `aria-controls="tv-mobile-drawer"` and uses `100svh` for mobile viewport chrome safety.
3. **Non-Color-Only Status & Telemetry Semantics**:
   - Every `StatusIndicator`, `SourceIndicator`, `ConnectionIndicator`, and `Alert` renders a distinct icon AND explicit text label so color-blind operators can reliably distinguish `Measured`, `Estimated`, `Normal`, `Warning`, and `Lockout` states.
4. **Post-Interaction Form Validation**:
   - `Input` and `PasswordInput` defer invalid styling (`.tv-user-invalid`) and `role="alert"` messages until field blur or form submission, avoiding premature red errors on blank forms.
5. **Motion & Contrast**:
   - Light and dark semantic tokens maintain high text contrast (`>= 4.5:1` for body text) and respect `@media (prefers-reduced-motion: reduce)`.
6. **Phase 13 Accessible Tabs & Container-Query Responsive Stacked Tables**:
   - `Tabs` implements `role="tablist"`, `role="tab"`, `aria-selected`, `aria-controls`, `role="tabpanel"`, roving `tabIndex`, keyboard `ArrowLeft`/`ArrowRight`/`Home`/`End` navigation, single-row horizontal scroll (`.tv-tablist`), and a non-color-only bottom border indicator (`::after`).
   - `DataTable` wraps every table in a keyboard-scrollable `.tv-table-container` (`role="region"`, `tabIndex={0}`, `container-type: inline-size`, `overscroll-behavior-x: contain`) and stacks rows cleanly below `560 px` via `@container (width < 560px)` with CSS `td::before { content: attr(data-label); }` headers.

---

## 2. Responsive Breakpoints Tested (`320 px` – `1920 px`)

| Viewport Class | Width | Navigation | KPI Grid |
|---|---|---|---|
| Compact Mobile | `320 px – 639 px` | Native `<dialog>` left drawer (`40×40 px` tap targets) | 1 column |
| Tablet | `640 px – 1023 px` | Native `<dialog>` left drawer + compact top bar | 2 columns |
| Desktop / Wide | `1024 px – 1920 px+` | Persistent collapsible sidebar (`256 px` / `72 px`) | 4 columns + 12-col detail grid |
