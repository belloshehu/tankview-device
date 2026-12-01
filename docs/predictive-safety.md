# TankView 2.0 — Predictive Safety Integration & Sensorless Boundary (Phase 7)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 7 Implemented (`DEC-SEC-04` Enforced — Physical Predictive Pumping DISABLED)  
**Primary Implementation**: `lib/SafetyManager/PredictiveSafetyInterface.h`, `lib/SafetyManager/SafetyPolicy.h`, `lib/SafetyManager/SafetyManager.cpp`, `lib/PredictionEngine/PredictionEngine.cpp`

---

## 1. Strict Safety Authority Separation

- `PredictionEngine` holds **NO** pointer or reference to `IRelay`, `Esp32Relay`, or mutable `PumpController`. It physically cannot energize or de-energize the pump relay.
- Every predictive proposal is an **advisory** `PredictiveRecommendationRecord` vetted synchronously by `SafetyManager::evaluatePredictiveProposal()` on Core 1.
- Under approved **`DEC-SEC-04`**:
  - `SafetyPolicyConfig::productionPhysicalRelayAllowed` remains **`false`**.
  - `SafetyPolicyConfig::predictiveActivationAllowed` remains **`false`** in production.
  - Physical predictive/sensorless pumping is **unconditionally rejected** (`PREDICTIVE_MODE_DISABLED` / `PHYSICAL_PREDICTIVE_PROHIBITED`).
  - Predictive pumping proposals are permitted **exclusively** inside isolated host mock simulations (`isSimulationInstance_ == true && policy_.simulationPredictiveAllowed && !proposal.isPhysicalRelay`) when independent overflow and dry-run protections are simulated as available.

---

## 2. Predictive Recommendation & Safety Veto Flow

```mermaid
flowchart TD
    PE["PredictionEngine (Core 0)\nGenerates Expiring PredictiveRecommendationRecord\n(ConfigRev-Tagged, Capped <= 0.80 x ExpDur)"] --> Q["Bounded RecommendationQueue [4]\n(Core 0 -> Core 1)"]
    Q --> STALE{"Expired OR\nConfigRev Mismatch?"}
    STALE -- "Yes" --> DROP["Reject Immediately on Dequeue\n(Increment staleRecommendationsRejected)"]
    STALE -- "No" --> SM["SafetyManager::evaluatePredictiveProposal()"]
    SM --> PROD{"Production Mode OR\nisPhysicalRelay == true?"}
    PROD -- "Yes" --> REJ_P["REJECT:\nPREDICTIVE_MODE_DISABLED /\nPHYSICAL_PREDICTIVE_PROHIBITED"]
    PROD -- "No (Isolated Sim Only)" --> GATES{"Check All Mandatory Gates:\n1. No Lockout / Critical Fault\n2. No High-Level Safety Active\n3. No Restart Restriction\n4. Install Verified & Config Valid\n5. Model READY & >= 5 Cycles\n6. Confidence >= 70% & Band <= 20%\n7. Age <= 60s & Runtime <= Cap\n8. Indep. Overflow + Dry-Run HW"}
    GATES -- "Any Gate Fails" --> REJ_G["REJECT with Specific\nPredictiveRejectionReason"]
    GATES -- "All Gates Pass" --> ALLOW["PERMITTED (Simulation Only)\nWith Capped Approved Max Duration"]
```

---

## 3. Prerequisites Before Any Future Physical Sensorless Activation

Physical sensorless pumping CANNOT be enabled in firmware until all four prerequisites are verified in Phase 18 hardware commissioning:
1. Verified independent hardwired high-level overflow cutout wired in series with the pump contactor coil.
2. Verified source-water / flow / AC-current dry-run hardware protection.
3. Explicit installation verification and administrator commissioning approval.
4. Bounded conservative runtime cap strictly enforced by `SafetyManager` and hardware watchdog.
