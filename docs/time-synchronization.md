# TankView 2.0 — Optional NTP Time Synchronization & Predictive Integration (Phase 8)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 8 Implemented  
**Primary Implementation**: `lib/TimeService/TimeService.*`, `lib/TimeService/NtpSyncManager.*`, `lib/PredictionEngine/PredictionEngine.cpp`

---

## 1. Separation of Monotonic Safety Timing and Wall-Clock Time

TankView enforces a strict architectural boundary between two clocks:
1. **Monotonic Clock (`IClock::millis()` / `TimeService::nowMonotonicMs()`)**:
   - Drives **all** safety timers, pump max runtime, anti-short-cycle cooldowns, watchdog supervision, sensor staleness, and reconnection backoff.
   - **Never** affected by NTP sync, wall-clock step jumps, timezone changes, or internet outages.
2. **Optional Wall-Clock Time (`TimeService::getWallClockEpochSec()`)**:
   - Stored internally in **UTC Unix epoch seconds** (`uint64_t`) alongside configurable `timezoneOffsetMinutes` (`-720..+840 min`, default `0` — zero hardcoded region/country).
   - Validated against plausible bounds (`epochSec >= 1704067200ULL`, i.e., `2024-01-01T00:00:00Z`) before transitioning `TimeValidity` from `UNSYNCHRONIZED` to `SYNCHRONIZED` (`TimeSource::NTP_FUTURE` / NTP).
   - Never fabricated when unsynchronized.

---

## 2. Asynchronous NTP Synchronization & Predictive Activation Flow

```mermaid
sequenceDiagram
    participant NET as NetworkTask (Core 0)
    participant NTP as NtpSyncManager (esp_sntp)
    participant TS as TimeService
    participant PE as PredictionEngine (Core 0)
    participant C1 as ControlSafetyTask (Core 1)

    Note over C1: Safety timers strictly use monotonic ms (100% isolated from NTP)
    NET->>NTP: tick(hasLocalIp=true, nowMs)
    NTP->>NTP: Start Non-Blocking SNTP Query (pool.ntp.org / time.nist.gov)
    alt Valid Plausible UTC Epoch (>= 2024-01-01) Received
        NTP->>TS: setWallClockUtc(epochSec, TimeSource::NTP_FUTURE, nowMs)
        TS-->>TS: Record lastSyncEpochSec, lastSyncMonoMs, TimeValidity = SYNCHRONIZED
        NTP->>NET: Notify WiFiManager (INTERNET_VERIFIED + syncAgeSec)
        NTP->>PE: onWallClockSynchronized(epochSec)
        Note over PE: Activates 24h x 2 Weekday/Weekend Consumption Buckets\n(Using UTC + Configurable timezoneOffsetMinutes)\nWithout Corrupting Existing Offline Duration/Rate Models
    else Offline / Timeout (15 s) / Implausible Timestamp (< 2024)
        NTP-->>NTP: Reject Invalid Epoch & Schedule Retry (300 s)
        NTP->>NET: Mark INTERNET_UNAVAILABLE (Local LAN Still Valid!)
        Note over PE: Continues Learning Fill Duration, Fill Rate,\nFloat Cycles & Flat Consumption Rate Offline
    end
```

---

## 3. Same-Boot Retroactive Timestamp Reconstruction Rule

When TankView boots offline (`bootId = N`), records events using monotonic uptime `monoMs`, and subsequently acquires a valid NTP sync **during the same boot (`bootId == N`)**, `TimeService::reconstructSameBootEpoch(recordBootId, recordMonoMs, outEpochSec)` can accurately reconstruct the wall-clock UTC timestamp:

$$\text{reconstructedEpoch} = \text{syncEpochSec} - \left\lfloor \frac{\text{syncMonoMs} - \text{recordMonoMs}}{1000} \right\rfloor$$

**Strict Integrity Safeguards**:
- If `recordBootId != currentBootId` (record came from a **prior** boot before power loss), reconstruction is **refused** (`returns false`) because the offline power-off duration between boots is unknown!
- If `TimeValidity != SYNCHRONIZED` or `recordMonoMs > syncMonoMs`, reconstruction returns `false`.
- Historical log records on disk are never silently mutated; reconstruction is explicit and auditable.
