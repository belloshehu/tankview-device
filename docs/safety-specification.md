# TankView 2.0 — Safety Specification

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 7 Implemented (Predictive Safety Boundary, `DEC-SEC-04`, and Lock-Free Core 1 Emergency Shutdown Isolation Verified on Host + ESP32 Compile — Physical Hardware Validation Pending)

---

## 1. Non-Negotiable Safety Invariants

1. **Fail-Safe Default OFF**: The pump relay (`PUMP_RELAY_PIN = GPIO25`, active-HIGH) MUST default to `OFF` on power-on, reset, brownout, watchdog timeout, or unhandled fault. Throughout Phases 2–7, `Esp32Relay` is instantiated with `safetyLockedOff = true`, `initSafeOff()`/`forceOff()` execute before any peripheral init, and Core 1 `ControlSafetyTask` continuously enforces safe-OFF.
2. **Centralized Safety Authority & Non-Permissive Production Policy (Phases 5–7)**: Sensor drivers (`lib/Sensors/`), `SensorManager`, `MenuManager`, `ButtonManager`, `StorageManager`, `PredictionEngine`, and `SafetyManager` MUST NEVER directly energize the pump relay. `PumpController` remains the sole relay owner and consults `SafetyManager` (`lib/SafetyManager/`, implementing `ISafetyAuthorizer`) before every start and continuously during pumping. `SafetyManager` retains a direct deactivation-only callback (`ImmediateShutdownFn`) that bypasses queued commands. `productionPhysicalRelayAllowed` remains strictly `false` (`PRODUCTION_RELAY_PROHIBITED`) pending Phase 18 hardware verification, and simulated instances unconditionally refuse `ctx.isPhysicalRelay == true`.
3. **Structured Fault Lifecycle & Persistent Lockout Survival (Phases 5–7)**: `FaultManager` (`lib/FaultManager/`) separates active vs. historical faults and severity vs. confidence, prevents configuration overrides from weakening mandatory critical protections, ensures fault acknowledgement or buzzer mute NEVER clears an active unsafe condition, and persists critical lockout state in NVS (`tv_saf` via `SafetyMetadataStore`). **Reboots, sensor switches, model resets, and non-safety factory resets (`FULL_NON_SAFETY_RESET`) MUST NOT clear an unresolved critical safety lockout.** If safety metadata in NVS is corrupted or unreadable, TankView enforces a conservative lockout policy.
4. **Software Priority Stop != Independent Hardware E-Stop**: The `SW1 + SW2` chord (`CHORD_SW1_SW2`) executes directly inside Core 1 `ControlSafetyTask` (never delayed by Core 0 `DisplayUiTask`), but does **NOT** replace a dedicated hardwired mechanical E-Stop or series overflow float cutout wired directly in the contactor coil circuit. See [hardware-safety-requirements.md](hardware-safety-requirements.md).
5. **No Silent Zero Substitution & No Fake Hardware Feedback**: Unavailable, uncalibrated, disconnected, saturated, or out-of-range readings report `measurementValid = false` and `OptionalFloat::none()`. Absent dry-run or contactor feedback hardware is explicitly reported as `UNAVAILABLE` / `NOT_AVAILABLE` — never fabricated or marked `CONFIRMED`.
6. **No Stale Data, Hidden Discrepancies, or Simulated Contamination**: Stale readings (`SENSOR_STALE`) and unresolved multi-sensor disagreements (`SENSOR_DISAGREEMENT`) immediately inhibit/stop pumping and latch lockout where critical. A valid high-level float stop is **never** ignored even if another sensor or prediction reads lower (`OVERFLOW_RISK_HIGH_LEVEL` / `HIGH_LEVEL_SAFETY_ACTIVE`). `MeasurementSource::SIMULATED` / `DataQuality::SIMULATED` is rejected in production control, production learning models, and cloud sync.
7. **Restricted Predictive Boundary (`DEC-SEC-04`, Phase 7)**:
   - In production, `SafetyPolicyConfig::predictiveActivationAllowed` is unconditionally `false`, `PumpMode::PREDICTIVE` cannot energize a physical relay, and `SafetyManager::evaluatePredictiveProposal()` always rejects physical proposals (`PREDICTIVE_MODE_DISABLED` / `PHYSICAL_PREDICTIVE_PROHIBITED`).
   - Predictive proposals are permitted ONLY in isolated mock simulations (`!isPhysicalRelay`) when all safety gates pass (no lockout/critical fault, no high-level safety active, no restart hold, verified installation, valid matching `configRevision`, `ModelState::READY`, not expired, `>= 5` cycles, confidence `>= 70%`, uncertainty band `<= 20%`, age `<= 60 s`, duration `<= cap`, and independent overflow + dry-run protections present).
   - Valid physical sensor measurements ALWAYS take immediate precedence over predictions during sensor recovery reconciliation.
8. **Storage & Multicore Safety Isolation (Phases 6–7)**:
   - Emergency shutdown (`ImmediateShutdownFn`) executes on Core 1 with **ZERO** inter-core mutexes, **ZERO** queue insertions, and **ZERO** NVS, LittleFS, or I2C calls.
   - `LittleFsAdapter::mount()` strictly uses `formatOnFail = false` — TankView NEVER auto-formats a failing filesystem.
   - Because ESP32 SPI flash writes briefly stall flash cache on both cores, production relay activation remains restricted until on-target physical shutdown latency is verified in Phase 18.

---

## 2. Explicit Hardware Safety Limitations (Current TankView V2 GPIO Table)

> [!CAUTION]
> **Critical Hardware Safety Gap — Read Before Field Deployment**:
> Based on the currently approved TankView V2 GPIO assignment table (`GPIO36` reed, `GPIO39` float, `GPIO34`/`23` HX710B, `GPIO21`/`22` LCD, `GPIO25` pump relay, `GPIO13` buzzer, `GPIO33`/`32` LEDs, `GPIO26`/`27` SW1/SW2):
> 1. **No Dedicated Independent Hardware Overflow Protection Verified**: A single software-monitored float switch on `GPIO39` does **NOT** constitute independent hardware overflow protection. Production installations MUST wire a dedicated mechanical high-level overflow cutout (NC float switch) **in electrical series** with the pump contactor coil so physical overflow cuts pump power even if the ESP32 hangs or software fails.
> 2. **No Dedicated Dry-Run Protection Inputs Wired Yet**: Source-water level, inlet flow meter (`PCNT`), and AC current monitoring pins remain `PIN_UNASSIGNED`. Until added and verified in hardware, software cannot guarantee dry-run protection.
> 3. **No Contactor Auxiliary Feedback Wired Yet**: `CONTACTOR_FEEDBACK_PIN` remains `PIN_UNASSIGNED`, so welded contactor detection is not yet physically available.
> 4. **GPIO39 External Pull Resistor Mandatory**: ESP32 `GPIO39` has no internal pull-up/pull-down; a missing external pull resistor will leave the float switch input floating and susceptible to EMI false triggers.
> 5. **GPIO25 External Pull-Down Recommended**: Add an external pull-down resistor on `GPIO25` (pump relay gate/optocoupler input) to guarantee the relay coil cannot glitch ON during ESP32 boot/reset before firmware executes `initSafeOff()`.
> 6. **Electrical Isolation & Mains Protection**: Software cannot replace upstream MCB/RCD, SPD surge protection, motor thermal overload relays, opto-isolated relay drivers, or flyback/snubber suppression across AC contactor coils.

---

## 3. Ongoing Phase 7–18 Safety Roadmap

- **Phase 7 (`PredictionEngine`)**: Predictive estimates remain strictly advisory (`LevelSource::ESTIMATED` with explicit uncertainty) and vetted through `SafetyManager::evaluatePredictiveProposal()` without ever weakening hard interlocks.
- **Phase 9–10 (`CommandGateway` & `AuthenticationManager`)**: All remote REST/WebSocket commands route exclusively through `CommandGateway` -> `SafetyManager` -> `PumpController`. `CommandGateway::revalidatePendingAuthorizations()` rejects queued remote commands if the originating session expired or was revoked before Core 1 execution, while local physical E-stop remains 100% unauthenticated and lock-free. No RBAC role—including `ADMINISTRATOR`—may ever weaken or bypass `SafetyManager` interlocks or the production physical relay OFF lock (`GPIO25`).
- **Phase 18 (Physical Bench Validation)**: Required before setting `productionPhysicalRelayAllowed = true` or unlocking `Esp32Relay` (`GPIO25`) on live hardware.


---

## Phase 17 Pump Safety During OTA Updates, Rollback & Recovery (2026-12-05)

- **Pre-OTA Safety Gate (`UpdateSafetyPolicy`)**: Before opening the inactive OTA partition, `SafetyManager::setMaintenanceInhibit(true)` and `PumpController::enterMaintenanceInhibit("firmware_update")` cancel all pending starts, stop any running pump cleanly (without generating a false E-stop lockout), confirm relay OFF, and reject updates if safe maintenance state cannot be established. Physical deactivation is never claimed as verified without physical feedback hardware.
- **Post-Reboot Safety & Lockout Persistence**: `GPIO25` initializes fail-safe OFF at Stage 1 of `setup()`; runtime `SafetyManager` lockout transitions are continuously persisted to `tv_saf/saf_meta_v1` in `networkTaskStep()` so active lockouts survive OTA updates, rollbacks, and factory resets. The pump is never energized during `BootValidationManager` self-tests.
- **Restricted Recovery Mode**: `FirmwareRecoveryManager` hard-inhibits pump starts (`setMaintenanceInhibit(true)`), disables optional workloads, and requires physical confirmation to exit (never auto-starting the pump).
- **GLCD Critical Safety Preemption**: `MenuManager::isCriticalAlertTakingPriority()` now preempts `FIRMWARE_STATUS`, `RECOVERY_MODE`, `PROVISIONING_ACTIVE`, `SECURITY_STATUS`, and `PHYSICAL_AUTH_PROMPT` so critical safety alerts always override ordinary update screens.
