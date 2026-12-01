# TankView 2.0 — Fault Response Policy Matrix

**Organization**: Sightek Nigeria Limited  
**Source of Truth**: [FaultResponsePolicy.h](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/lib/FaultManager/FaultResponsePolicy.h), [FaultCode.cpp](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/lib/FaultManager/FaultCode.cpp)

---

## 1. Response Policy Flags (`FaultResponseMask`)

Every fault maps to an explicit combination of nine response flags:
1. `RESP_LOG_ONLY` — Record in `SafetyEventLog` and active/historical fault tables
2. `RESP_DISPLAY_WARNING` — Display on GLCD monitoring/alert screens
3. `RESP_WARNING_INDICATOR` — Activate priority Red LED / buzzer indicator pattern
4. `RESP_INHIBIT_START` — Prohibit new pump starts
5. `RESP_STOP_PUMP` — Immediately stop active pumping
6. `RESP_ENTER_LOCKOUT` — Latch `SafetyState::LOCKOUT` and `PumpState::FAULT_LOCKOUT`
7. `RESP_REQUIRE_ACK` — Require explicit user acknowledgement
8. `RESP_REQUIRE_INSTALL_VERIFY` — Require installation verification before enabling actuation
9. `RESP_REQUIRE_SERVICE` — Flag physical inspection / hardware service required

---

## 2. Non-Weakening Safety Invariant

`FaultResponsePolicyTable::setOverride(code, requestedMask)` enforces:
- If `meta.mandatoryNonDisableable == true`, any override where `(requestedMask & meta.defaultResponse) != meta.defaultResponse` is **rejected (`returns false`)**.
- Mandatory protections may only be *strengthened* (additional flags OR-ed in), never disabled or weakened via user configuration.

---

## 3. Default Fault Response Matrix (By Fault Group)

| Fault Group | Log | Display | Indicator | Inhibit Start | Stop Pump | Lockout | Require Ack | Install Verify | Service | Mandatory |
|---|---|---|---|---|---|---|---|---|---|---|
| **Emergency Stop (`600`), Sensor Disagreement (`106`), Max Runtime (`300`), Float/Fill Duration (`122`/`203`), Dry-Run Alarm (`221`), Watchdog Reset (`501`), Config Invalid/Corrupt (`400`/`401`)** | Yes | Yes | Yes | Yes | Yes | Yes | Yes | — | — | **Yes** |
| **Contactor Feedback Mismatch (`310`/`311`), Relay Failure (`312`), Electrical Overload (`320`), Loop Overrun (`502`), Critical Heap (`504`)** | Yes | Yes | Yes | Yes | Yes | Yes | Yes | — | Yes | **Yes** |
| **Abnormal Filling (`200`/`201`/`202`)** | Yes | Yes | Yes | Yes | Yes | Yes | Yes | — | — | **Yes** |
| **High-Level Overflow Stop (`210`)** | Yes | Yes | Yes | Yes | Yes | — | Yes | — | — | **Yes** |
| **Float Chatter (`120`)** | Yes | Yes | Yes | Yes | Yes | — | Yes | — | — | **Yes** |
| **Active Sensor Faults (`100`–`104`, `108`–`110`, `130`, `132`, `140`–`141`)** | Yes | Yes | Yes | Yes | Yes | — | — | — | — | **Yes** |
| **Installation Unverified (`415`), Production Lock (`601`)** | Yes | Yes | — | Yes | — | — | — | Yes | — | **Yes** |
| **Rapid Cycling (`301`), Unexpected Reset (`500`), Float Freq (`121`), Storage Failure (`410`)** | Yes | Yes | Yes | Yes | — | — | — | — | — | Mixed |
| **Sensor Noise (`105`), Reed Osc (`131`), Suspected Leak/Drift (`142`/`143`), Heap Warn (`503`)** | Yes | Yes | Yes | — | — | — | — | — | — | No |
| **Dry-Run HW Unavailable (`220`), LCD Comm (`510`)** | Yes | — | — | — | — | — | — | — | — | No |
