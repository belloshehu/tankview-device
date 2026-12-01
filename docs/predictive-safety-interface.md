# TankView 2.0 — Future Predictive Safety Interface (Phase 5 Boundary)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Interface Defined & Strictly Disabled in Phase 5 (Activation Deferred to Phase 7+ & Hardware Sign-Off)

---

## 1. Predictive Pumping Proposal Contract

Defined in [PredictiveSafetyInterface.h](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/lib/SafetyManager/PredictiveSafetyInterface.h), every future Phase 7 `PredictionEngine` recommendation must supply:

| Field | Type | Safety Purpose |
|---|---|---|
| `estimatedWaterLevelPct` | `float` | Virtual estimated level (never presented as direct measurement) |
| `lowerLevelBoundPct` / `upperLevelBoundPct` | `float` | Explicit uncertainty interval (`upper - lower <= 20%` gate) |
| `predictionConfidencePct` | `float` | Model confidence (`>= 80%` minimum gate) |
| `predictionAgeMs` | `TimeMs` | Freshness gate (`<= 60,000 ms`) |
| `proposedDurationSec` | `uint32_t` | Requested bounded run duration |
| `maxPermittedDurationSec` | `uint32_t` | Conservative upper cap (`proposed <= cap`) |
| `supportingHistoryCycles` | `uint16_t` | Minimum trustworthy `learningEligible` cycles (`>= 5`) |
| `directSensorAvailable` | `bool` | Distinguishes assisted prediction vs. sensorless fallback |
| `modelRevision` | `uint32_t` | Auditability & persistence alignment |

---

## 2. Future Predictive Safety Integration Diagram

```mermaid
flowchart TD
    PE["Future Phase 7: PredictionEngine\n(Emits PredictivePumpingProposal)"] --> GATE1{"Phase 5 Policy:\npredictiveActivationAllowed?"}
    GATE1 -- "false (Phase 5 Default)" --> DENY0["REJECT:\nPREDICTIVE_MODE_DISABLED"]
    GATE1 -- "true (Future Approved)" --> GATE2{"No LOCKOUT &\nNo CRITICAL Fault?"}
    GATE2 -- "No" --> DENY1["REJECT:\nLOCKOUT / CRIT_FAULT"]
    GATE2 -- "Yes" --> GATE3{"Installation Verified &\nConfig Valid?"}
    GATE3 -- "No" --> DENY2["REJECT:\nINST_UNVER / CFG_INVALID"]
    GATE3 -- "Yes" --> GATE4{"History >= 5 cycles &\nConfidence >= 80% &\nUncertainty <= 20% &\nAge <= 60 s?"}
    GATE4 -- "No" --> DENY3["REJECT:\nLOW_HISTORY / LOW_CONF /\nHIGH_UNCERT / STALE_PRED"]
    GATE4 -- "Yes" --> GATE5{"Independent HW Overflow\nProtection Verified &\nDuration <= Conservative Cap?"}
    GATE5 -- "No" --> DENY4["REJECT:\nNO_INDEP_PROT / DUR_CAP"]
    GATE5 -- "Yes" --> ALLOW["SafetyManager Permits\nBounded Predictive Run\n(Full Interlocks Still Active!)"]

    style PE stroke-dasharray: 5 5
```

> [!IMPORTANT]
> In Phase 5, `SafetyPolicyConfig::predictiveActivationAllowed` is unconditionally `false`, `SafetyPolicyConfig::validate()` rejects `true`, `PumpMode::PREDICTIVE` returns `NOT_READY`, and `SafetyManager::evaluatePredictiveProposal()` always returns `PREDICTIVE_MODE_DISABLED`.
