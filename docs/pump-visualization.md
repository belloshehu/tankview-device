# TankView 2.0 — Pump Visualization & Runtime Monitoring

**Implementation:** [PumpAndFlow.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/components/monitoring/PumpAndFlow.tsx)

---

## 1. Visual Pump States (`PumpVisualization`)

`PumpVisualization` renders a compact SVG impeller housing using compositor-only `transform: rotate(...)` animations:

- **Stopped / Idle / Off**: Static neutral housing and blades.
- **Start Pending**: Slow amber impeller rotation (`2.4 s/rev`) indicating command acceptance awaiting verification.
- **Commanded Running**: Smooth primary rotation (`1.1 s/rev`) when `pumpState === 'RUNNING'` and connected.
- **Cooldown / Stopping**: Static amber indicator with cooldown countdown.
- **Fault Lockout**: Static high-contrast danger ring (`--tv-danger`), zero rotation.
- **Disconnected**: Neutral offline ring, rotation halted immediately.

## 2. Commanded vs. Verified Physical Honesty

- `PumpVisualization` always separates **Relay State (`ON`/`OFF`)** from **Physical State (`Verified Running` / `Verified Off` / `Physical State Unverified`)** and displays the bench safety banner whenever `physicalActivationPermitted === false`.
- `PumpRuntimeCard` interpolates elapsed session seconds locally at 1 Hz between telemetry frames for smooth UI display and reconciles immediately on every backend update. **All runtime caps and shutdowns are enforced strictly by ESP32 Core 1 `SafetyManager`**, never by browser timers.
- `FillingProgress` uses a semantic native `<progress class="tv-progress">` bar, showing measured `start -> current -> target` level progress for continuous/discrete sensors or explicitly labelled duration-based progress for float switches.
