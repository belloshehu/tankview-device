# TankView 2.0 — Time Management & Honest Historical Aggregation (Phase 6)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 6 Implemented  
**Primary Implementation**: `lib/TimeService/TimeTypes.h`, `TimeService.h`, `TimeService.cpp`, `lib/Statistics/OperationalStatistics.h/.cpp`, `lib/Statistics/HistoricalAggregator.h/.cpp`

---

## 1. Offline Time Reality on ESP32

TankView 2.0 operates 100% offline and does not currently include an external battery-backed RTC on the confirmed V2 PCB (`DEC-HW-05`). ESP32 internal monotonic timers reset to zero on every power cycle, and software wall-clock time does not survive power outages unless synchronized from an external source.

`TimeService` enforces strict temporal honesty:
- **`bootId` (`uint32_t`)**: Persisted in NVS (`tv_time/boot_id`) and incremented once on every startup. Every historical record stamps its `bootId` alongside `monotonicMs`.
- **Cross-Boot Protection**: `TimeService::elapsedBetween(startBootId, startMs, endBootId, endMs)` returns `false` whenever `startBootId != endBootId`, making it impossible to accidentally subtract monotonic timestamps from two different boots.
- **Rollover-Safe Monotonic Arithmetic**: Uses unsigned 32-bit subtraction (`nowMs - startMs`) to handle 49.7-day `millis()` wraparound safely within a single boot.
- **Explicit `TimeValidity` & `TimeSource`**:
  - `TimeValidity`: `UNAVAILABLE`, `UNSYNCHRONIZED`, `VALID_SYNCED`
  - `TimeSource`: `NONE`, `USER_MANUAL`, `MOBILE_APP`, `NTP_FUTURE`, `EXTERNAL_RTC_FUTURE`
- **No Fabricated Wall Clocks**: Until `syncWallClock()` is called with a valid epoch timestamp, `wallClockEpochSec` is `0` and `timeValidity` is `UNSYNCHRONIZED`.

---

## 2. Historical Aggregation Flow

```mermaid
flowchart TD
    REQ["Aggregation Request\n(Mode: BOOT_RELATIVE / SESSION_BASED /\nDAILY / WEEKLY / MONTHLY)"] --> CAL_CHK{"Calendar Mode?\n(DAILY / WEEKLY / MONTHLY)"}
    CAL_CHK -- "Yes" --> SYNC_CHK{"TimeService Validity\n== VALID_SYNCED?"}
    SYNC_CHK -- "No" --> REJ["Reject Calendar Aggregation\n(Return valid=false, reason=WALL_CLOCK_UNSYNCED)\nNever Fabricate Daily/Weekly/Monthly Totals!"]
    SYNC_CHK -- "Yes" --> STREAM["Bounded Streaming Scan Over\nLittleFS Rotating Segments\n(Fixed Stack Buffer, Zero Full-DB Load)"]
    CAL_CHK -- "No (BOOT_RELATIVE /\nSESSION_BASED)" --> STREAM
    STREAM --> FILTER["Filter by Record Type, DataQuality\n& Exclude SIMULATED Records"]
    FILTER --> ACC["Accumulate Bounded Summary\n(Session Count, Commanded Runtime,\nAvg/Min/Max Duration, Incomplete Count, Faults)"]
    ACC --> OUT["Return AggregationSummary\n(with timeValidity & dataQuality metadata)"]
```

---

## 3. Operational Statistics (`OperationalStatistics`)

Maintains 15 lifetime and rolling operational counters in DRAM with periodic NVS checkpointing (`600 s` default):
- `totalPumpStarts`, `totalCompletedSessions`, `totalInterruptedSessions`, `totalAbnormalSessions`
- `totalCommandedPumpRuntimeSec` *(explicitly labeled **commanded** — not contactor-verified until feedback hardware exists)*
- `totalVerifiedPumpRuntimeSec` *(remains `0` when contactor feedback hardware is unavailable)*
- `lastSessionDurationSec`, `averageSessionDurationSec`, `longestSessionDurationSec`
- `totalFaultCount`, `criticalFaultCount`, `totalEmergencyStops`
- `totalBootCount`, `unexpectedResetCount`, `totalFloatTransitions`

---

## 4. GLCD Display Rules for Time & Statistics

- The **Statistics** GLCD screen (`MenuView::STATISTICS`) displays `Total sessions`, `Cmd runtime`, `Last/Avg dur`, `Recent faults`, `Storage %`, and `History avail`.
- Calendar labels (`Today`, `This week`, `This month`) are **never rendered** unless `TimeService::isWallClockSynced()` is `true`.
- The **Storage Diagnostics** GLCD screen (`MenuView::STORAGE_DIAGNOSTICS`) displays `FS status`, `Used/Free KiB`, `Pending writes`, `Last error`, `Last write`, and `Time sync` (`UNSYNC` / `SYNCED`).
