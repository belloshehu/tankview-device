# TankView 2.0 — Hardware Safety Requirements & Software Protection Boundaries

**Organization**: Sightek Nigeria Limited  
**Document Status**: Mandatory Engineering Review Before Production Commissioning (Phase 18)

---

## 1. Software Protection vs. Independent Physical Protection

> [!CAUTION]
> **Software Monitoring Alone Does NOT Guarantee Physical Safety**:
> Firmware safety checks (`SafetyManager`, `FaultManager`, `PumpController`, `esp_task_wdt`) provide deterministic software defense-in-depth, **NOT** SIL-rated hardware safety. Software cannot protect against welded relay/contactor contacts, power-supply latch-up, corrupted GPIO hardware states, or mains electrical hazards.

| Protection Layer | Software Role (Phase 5 Implemented) | Mandatory Physical Hardware Role (External / PCB) | Current TankView V2 Hardware Status |
|---|---|---|---|
| **Overflow Protection** | Evaluates valid high-level float, thresholds, runtime caps; stops pump on high-level indication | Dedicated mechanical NC high-level overflow float wired **in direct electrical series** with pump contactor coil | **UNVERIFIED / MISSING** (`OVERFLOW_SWITCH_PIN = PIN_UNASSIGNED`; single `GPIO39` float is software-monitored only) |
| **Relay Boot-OFF Safety** | Pre-writes `LOW` before `OUTPUT`, `safetyLockedOff = true`, `ProductionSafetyAuthorizer` lock | External pull-down resistor (`10 kΩ`) on `GPIO25` relay driver input + opto-isolated driver + flyback diode / AC snubber | **VERIFY ON PCB SCHEMATIC & OSCILLOSCOPE** |
| **Emergency Stop** | `CHORD_SW1_SW2` software priority stop; `SafetyManager::triggerEmergencyStop()` | Hardwired latching NC mechanical E-Stop pushbutton interrupting contactor coil power directly | **NOT WIRED** (`EMERGENCY_STOP_PIN = PIN_UNASSIGNED`) |
| **Contactor / Relay Feedback** | `IPumpFeedbackProvider` detects welded contacts (`PUMP_FEEDBACK_STILL_OPERATING`) & failed closure when available | Galvanically isolated auxiliary NO/NC contactor contact wired to dedicated ESP32 input | **NOT WIRED** (`CONTACTOR_FEEDBACK_PIN = PIN_UNASSIGNED`) |
| **Dry-Run Protection** | `IDryRunEvidenceProvider` + conservative runtime caps + abnormal filling detector | Source-water level probe, inlet flow meter (`PCNT`), motor protection relay, or AC current transformer | **NOT WIRED** (`SOURCE_LEVEL_PIN`, `FLOW_INLET_PIN` = `PIN_UNASSIGNED`) |
| **Float Input Integrity (`GPIO39`)** | Debouncing, chatter detection, switching frequency supervision | Mandatory external pull-up or pull-down resistor (`GPIO39` is input-only with **no internal pull resistors**) + RC/TVS filtering | **VERIFY ON PCB** |
| **Mains & Motor Protection** | `ElectricalFeedback` fault hooks when AC monitor installed | Upstream MCB, RCD (30 mA), Type-2 SPD surge arrester, motor thermal overload relay, reinforced galvanic isolation | **EXTERNAL PANEL MANDATORY** |

---

## 2. Commissioning Prerequisites to Lift Production Relay Lock

The Phase 5 production relay prohibition (`productionPhysicalRelayAllowed = false`, `Esp32Relay` `safetyLockedOff = true`) MUST NOT be lifted until ALL of the following are verified and signed off in Phase 18:
1. Verified external `GPIO25` pull-down resistor and zero boot-glitch oscilloscope capture across cold boot, brownout, and watchdog reset.
2. Verified external pull resistor and wiring polarity on `GPIO39` (`FLOAT_SWITCH_PIN`).
3. Independent series hardware overflow cutout verified in physical pump contactor circuit.
4. Upstream MCB/RCD/motor thermal overload verified by qualified electrical technician.
5. Explicit written approval from Sightek Nigeria Limited engineering lead.
