# TankView 2.0 — Historical Data Model & Record Framing (Phase 6)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 6 Implemented  
**Primary Implementation**: `lib/HistoricalStorage/HistoricalRecord.h`, `HistoricalRecord.cpp`, `HistoricalPayloads.h`, `HistoricalPayloads.cpp`, `lib/DataQuality/DataQuality.h`

---

## 1. Portable Framed Binary Envelope

Every historical record written to LittleFS (`datafs`) uses a uniform, little-endian, padding-free framed binary layout (`HistoricalRecordEnvelope`). Raw C++ structures are never written directly to flash.

### Frame Layout (`44 B` Header + Variable Payload + `4 B` CRC32 = `48 B` Framing Overhead)

| Offset | Size (B) | Field | Type | Purpose |
|---:|---:|---|---|---|
| `0` | 4 | `magic` | `uint32_t` | Frame sync marker `0x54564852` (`"TVHR"`) |
| `4` | 4 | `recordId` | `uint32_t` | Monotonic local record identifier |
| `8` | 4 | `sequenceNumber` | `uint32_t` | Monotonic sequence for ordering & future cloud sync checkpoints |
| `12` | 1 | `recordType` | `uint8_t` | `PUMP_SESSION` (1), `WATER_LEVEL` (2), `FLOAT_TRANSITION` (3), `CONSUMPTION_OBS` (4), `FAULT_RECORD` (5), `SAFETY_EVENT` (6) |
| `13` | 1 | `schemaVersion` | `uint8_t` | Independent per-record-type schema version |
| `14` | 4 | `bootId` | `uint32_t` | Persistent boot counter preventing cross-boot monotonic mixing |
| `18` | 4 | `monotonicMs` | `uint32_t` | Boot-relative millisecond timestamp |
| `22` | 8 | `wallClockEpochSec` | `uint64_t` | Unix epoch seconds (`0` when wall clock unsynchronized) |
| `30` | 1 | `timeValidity` | `uint8_t` | `UNAVAILABLE` (0), `UNSYNCHRONIZED` (1), `VALID_SYNCED` (2) |
| `31` | 1 | `dataQuality` | `uint8_t` | `VALID` (0), `DEGRADED` (1), `INCOMPLETE` (2), `INVALID` (3), `SIMULATED` (4) |
| `32` | 4 | `configRevision` | `uint32_t` | Active device configuration revision at capture time |
| `36` | 4 | `calibrationRevision` | `uint32_t` | Active sensor calibration revision at capture time |
| `40` | 1 | `syncEligible` | `uint8_t` | `1` if eligible for future cloud sync (`0` for `SIMULATED`) |
| `41` | 1 | `flags` | `uint8_t` | Reserved bitflags |
| `42` | 2 | `payloadLength` | `uint16_t` | Exact payload byte length (`<= 192 B` `kMaxPayloadBytes`) |
| `44` | `N` | `payload` | `uint8_t[N]` | Type-specific portable little-endian binary payload |
| `44+N` | 4 | `crc32` | `uint32_t` | IEEE 802.3 CRC32 covering bytes `[0 .. 44+N)` |

---

## 2. Historical Record Lifecycle Diagram

```mermaid
flowchart LR
    EVENT["Domain Event\n(Session / Level / Float /\nObservation / Fault)"] --> TAG["Stamp Metadata\n(TimeService BootID + Monotonic +\nTimeValidity + ConfigRev + CalRev)"]
    TAG --> QUAL["Classify DataQuality\n(VALID / DEGRADED / INCOMPLETE /\nINVALID / SIMULATED)\n& LearningEligibility"]
    QUAL --> ENC["Encode Payload\n(BinaryWriter Little-Endian)\n& Build HistoricalRecordEnvelope"]
    ENC --> ENQ["Enqueue in Bounded RAM Queue [24]\n(Non-Blocking; Critical Priority)"]
    ENQ --> FLUSH["Scheduled Batch Flush (30 s)\nor High-Water Flush"]
    FLUSH --> CRC["Append 44B Header + Payload + 4B CRC32\nto Active LittleFS Segment (datafs)"]
    CRC --> ROT{"Segment >= 16 KiB\nor FS >= 75%?"}
    ROT -- "Yes" --> PRUNE["Rotate Segment / Prune Oldest\n(Preserve Critical Lockouts & Config)"]
    ROT -- "No" --> READY["Readable via Streaming Pagination\n(LearningDataRepository / Aggregator / JSON)"]
    PRUNE --> READY
```

---

## 3. Exact Record Sizes & Estimated Daily Storage Consumption

| Repository / Log Path | Record Type | Payload Size | Total Frame Size | Normal Daily Volume | Est. Daily Flash Write |
|---|---|---:|---:|---|---:|
| `/history/sessions/` (`sess_0..2.bin`) | `PersistedPumpSession` | `96 B` | **`144 B`** | 4–12 sessions/day | `0.6 – 1.7 KiB/day` |
| `/history/levels/` (`lvl_0..2.bin`) | `PersistedWaterLevelRecord` | `51 B` | **`99 B`** | 288 periodic (5 min) + ~30 delta/events | `~30.7 KiB/day` (continuous) / `~0 KiB/day` (float-only) |
| `/history/float-transitions/` (`flt_0..2.bin`) | `PersistedFloatTransitionRecord` | `29 B` | **`77 B`** | 8–24 transitions/day | `0.6 – 1.8 KiB/day` |
| `/history/observations/` (`obs_0..2.bin`) | `PersistedConsumptionObservation` | `48 B` | **`96 B`** | 4–12 pump-OFF windows/day | `0.4 – 1.1 KiB/day` |
| `/history/faults/` (`fltrec_0..2.bin`) | `PersistedFaultRecord` | `35 B` | **`83 B`** | 0–5 faults/day (rate-limited) | `0 – 0.4 KiB/day` |
| `/history/safety-events/` (`sevt_0..2.bin`) | `PersistedSafetyEventRecord` | `27 B` | **`75 B`** | 0–10 events/day | `0 – 0.7 KiB/day` |

- **Total Typical Daily Write Budget**:
  - **Float-switch-only deployment**: `~2 – 5 KiB/day` (months of bounded history inside `datafs`).
  - **Continuous pressure/reed deployment**: `~32 – 36 KiB/day` (10+ days of detailed history inside the `384 KiB` retention cap before oldest segments rotate cleanly).

---

## 4. Data Quality & Learning Eligibility (`lib/DataQuality/DataQuality.h`)

| `DataQuality` | Meaning | Production Learning Eligibility |
|---|---|---|
| `VALID` | Measured from healthy calibrated/configured sensor under normal operation | Eligible (subject to timing vs. volumetric capability) |
| `DEGRADED` | Measured via fallback sensor or degraded health condition | Excluded from primary baseline learning; retained for diagnostics |
| `INCOMPLETE` | Interrupted session (power loss / reboot) or partial cycle | **Excluded** from normal learning; retained for reliability analytics |
| `INVALID` | Sensor fault, uncalibrated reading, or consistency failure | **Excluded** from learning |
| `SIMULATED` | Produced by `TankSensorSimulator` or host test fixture | **Strictly excluded** from production learning and cloud sync (`syncEligible = false`) |

`LearningEligibility` explicitly separates:
- **`timingEligible`**: True when start/stop duration is valid (e.g., valid `FLOAT_SWITCH` cycle, valid `RESISTIVE_REED` or `PRESSURE_HX710` session).
- **`volumetricEligible`**: True ONLY when start/end levels are valid continuous/discrete measurements AND a calibrated `TankModel` exists (`volumeLiters` physically valid).

---

## 5. Future Web / Cloud Serialization & Sync Checkpoints

- `HistoricalRecordEnvelope::toJsonSummary()` formats any record deterministically into a fixed-size caller-provided `char*` buffer (zero heap allocations) for future Phase 9 REST/WebSocket APIs.
- Each record carries a monotonic `sequenceNumber` and `syncEligible` flag. `StorageManager::getCloudSyncCheckpoint()` / `setCloudSyncCheckpoint()` persists the last acknowledged sync sequence in NVS (`tv_meta/sync_seq`) for future Phase 19 offline-first synchronization without performing any network activity in Phase 6.
