# TankView 2.0 — Structured Fault Management System

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 5 Implemented (Compile + Native Unity Verified)

---

## 1. Fault Data Model (`FaultRecord`)

`FaultManager` (`lib/FaultManager/`) maintains two strictly separated bounded collections (zero dynamic heap allocation):
- **Active Fault Table**: `active_[16]` (`FAULT_MAX_ACTIVE = 16`), kept sorted highest-severity-first (`CRITICAL -> ERROR -> WARNING -> INFO`) so the GLCD and safety decision logic always surface the most urgent fault first.
- **Historical Fault Ring Buffer**: `history_[24]` (`FAULT_HISTORY_SIZE = 24`), archiving cleared faults with `active = false`.
- **Safety Event Log**: `SafetyEventLog` (`32` entries, `SAFETY_EVENT_RATE_LIMIT_MS = 5000 ms`) capturing all 14 safety event types with embedded sensor and pump telemetry context.

Each `FaultRecord` contains all 18 required fields plus explicit simulation provenance (`simulatedFault`):
`faultId`, `code`, `category`, `severity`, `confidence`, `source`, `description`, `firstOccurrenceMs`, `lastOccurrenceMs`, `occurrenceCount`, `active`, `acknowledged`, `latched`, `recoveryEligible`, `evidenceValue`, `evidenceAux`, `evidenceText`, `recommendedAction`, `configRevision`, `relatedSessionId`, and `simulatedFault`.

---

## 2. Classification: Category, Severity & Confidence Separation

- **10 Categories (`FaultCategory`)**: `SENSOR`, `HYDRAULIC`, `ELECTRICAL`, `PUMP`, `CONFIGURATION`, `STORAGE`, `SYSTEM`, `COMMUNICATION`, `SAFETY`, `PREDICTIVE`.
- **4 Severity Levels (`FaultSeverity`)**: `INFO`, `WARNING`, `ERROR`, `CRITICAL`.
- **3 Confidence Levels (`FaultConfidence`)**: `SUSPECTED`, `PROBABLE`, `CONFIRMED`.

Severity and confidence remain strictly orthogonal:
- A `SUSPECTED` hydraulic fault (`WATER_LEVEL_NOT_INCREASING`, `FILLING_PROGRESS_INSUFFICIENT`) can still hold `ERROR` severity and immediately stop the pump because continued pumping cannot be proven safe.
- Hardware-dependent faults without installed hardware (dry run without flow/current/source sensing; welded relay without contactor auxiliary feedback) are **never** fabricated or marked `CONFIRMED`.

---

## 3. Fault Detection Lifecycle Diagram

```mermaid
flowchart TD
    OBS["Condition Observed\n(Sensor / Filling / System / Feedback)"] --> CRIT{"Severity ==\nCRITICAL?"}
    CRIT -- "Yes (Immediate)" --> RAISE["raiseFault()\nNo confirmation delay!"]
    CRIT -- "No" --> CNT["Increment failStreak\n(reset clearStreak)"]
    CNT --> CONF{"failStreak >=\nconfirmCount?"}
    CONF -- "No" --> WAIT["Continue observing"]
    CONF -- "Yes" --> RAISE
    RAISE --> DUP{"Already in\nactive_[]?"}
    DUP -- "Yes" --> UPD["Preserve firstOccurrenceMs\nUpdate lastOccurrenceMs, count++\nrecoveryEligible = false\nUpgrade severity/confidence if higher"]
    DUP -- "No" --> INS["Insert into active_[]\nSort highest-severity-first\nLog FAULT_DETECTED"]
    UPD & INS --> COND{"Triggering condition\ncleared?"}
    COND -- "No" --> STAY["Remain ACTIVE\n(Ack does NOT clear!)"]
    COND -- "Yes" --> ELIG["markConditionCleared()\nrecoveryEligible = true"]
    ELIG --> LATCH{"Latched or\nLockout / Ack req?"}
    LATCH -- "No" --> ARCH["Archive to history_[]\nLog FAULT_CLEARED"]
    LATCH -- "Yes" --> WAIT_RST["Await controlled reset\n(clearEligibleFaults)"] --> ARCH
```

---

## 4. Fault Severity Evaluation Diagram

```mermaid
flowchart LR
    ACT["Active Fault Table\n(Sorted Highest-First)"] --> CHK_L{"Any RESP_ENTER_LOCKOUT\nor Latched CRITICAL?"}
    CHK_L -- "Yes" --> LOCK["SafetyState:\nSHUTDOWN_REQUIRED -> LOCKOUT\nLED: Red Steady / Fast Blink"]
    CHK_L -- "No" --> CHK_S{"Any RESP_STOP_PUMP?"}
    CHK_S -- "Yes" --> STOP["SafetyState:\nSHUTDOWN_REQUIRED -> RESTRICTED\nLED: Red Slow Blink"]
    CHK_S -- "No" --> CHK_I{"Any RESP_INHIBIT_START\nor Cooldown?"}
    CHK_I -- "Yes" --> REST["SafetyState: RESTRICTED\nStart Inhibited"]
    CHK_I -- "No" --> CHK_W{"Any WARNING or\nSecondary Fallback?"}
    CHK_W -- "Yes" --> DEG["SafetyState: DEGRADED\nConservative Runtime Cap"]
    CHK_W -- "No" --> NORM["SafetyState: NORMAL\n(Still respects Prod Lock)"]
```
