# TankView 2.0 — Real-Time Dashboard Safety Alerts & Fault Handling

**Implementations:** [SafetyWidgets.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/components/safety/SafetyWidgets.tsx), [telemetryStore.ts](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/stores/telemetryStore.ts)

---

## 1. Real-Time Fault Notification Architecture

```mermaid
flowchart LR
    Core1["ESP32 Core 1\nSafetyManager + FaultManager"] --> WS["WS fault.active / fault.event\n+ safety.status"]
    WS --> Store["telemetryStore.ts\nactiveFaults + notifiedFaultKeys dedup"]
    Store --> Banner["FaultAlertBanner\nPersistent High-Contrast Alert\n(Never auto-dismisses; zero rapid flash)"]
    Store --> Toast["ToastRegion\nDeduplicated polite notification\n(critical: 8s, standard: 5s)"]
    Store --> Chart["chartStore.ts\nFAULT Event Marker"]
    Banner --> Ack["POST /api/v1/faults/acknowledge\n(FAULT_ACKNOWLEDGE perm;\nclearsActiveUnsafeCondition: false)"]
    Banner --> Reset["ConfirmationDialog -> POST /api/v1/faults/reset\n{confirmed: true} (FAULT_RESET_REQUEST perm;\nautoStartsPump: false)"]
```

---

## 2. Safety & Accessibility Guarantees

- **Persistent Visibility**: Critical faults and lockouts stay pinned inside `FaultAlertBanner` at the top of `OverviewPage`, `PumpPage`, and `SafetyPage` in both Light and Dark themes — they never vanish when a toast expires.
- **No Flashing Seizure Hazards (WCAG 2.3.1)**: Safety banners rely on high-contrast semantic colors (`--tv-danger-soft`/`--tv-danger-text`), bold borders, icons, and text — never rapid flashing or strobing.
- **Honest Recovery Semantics**: Acknowledging a fault never clears an active physical hazard (`clearsActiveUnsafeCondition: false`), and resetting a cleared lockout requires explicit `ConfirmationDialog` approval and never automatically starts the pump (`autoStartsPump: false`).
