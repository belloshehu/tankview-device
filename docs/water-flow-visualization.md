# TankView 2.0 — Water Flow Pipe Visualization

**Implementation:** `WaterFlowPipe` in [PumpAndFlow.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/components/monitoring/PumpAndFlow.tsx)

---

## 1. Truthful Flow Semantics

- **Commanded Filling vs. Verified Flow**:
  - When `flowFeedbackAvailable === false` (current hardware baseline without inlet flow meter) and `pumpState === 'RUNNING' && commandedRelayState === 'ON'`, the inlet pipe animates translucent flow pulses explicitly labelled **"Commanded filling (physical flow unverified)"**.
  - When `flowFeedbackAvailable === true` and `verifiedFlowLpm > 0`, the pipe displays green pulses labelled **"Verified inlet flow: X.X L/min"**.
- **Fault & Disconnection Safety**: Any critical fault, lockout, pump stop, or controller disconnection immediately halts pipe animation and updates the accessible text label (`Inlet stopped (fault active)` / `Flow state unknown (disconnected)`).
- **Outlet Pipe Discipline**: The outlet pipe on `AnimatedTank` remains static unless dedicated verified outlet flow telemetry exists; TankView never fabricates outlet flow animations merely because water level decreases.
