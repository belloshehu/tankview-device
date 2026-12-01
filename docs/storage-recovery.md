# TankView 2.0 — Power-Loss Safety, Corruption Recovery & Boot Restoration (Phase 6)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 6 Implemented  
**Primary Implementation**: `lib/ConfigurationStorage/DeviceConfigStore.cpp`, `lib/ConfigurationStorage/SafetyMetadataStore.cpp`, `lib/HistoricalStorage/HistoricalLogFile.cpp`, `lib/StorageManager/StorageManager.cpp`

---

## 1. Power-Loss Threat Model

Water controllers in residential and commercial environments experience abrupt mains outages, brownouts, and watchdog resets. TankView 2.0 treats power loss as a normal operational condition rather than an edge case across four persistence boundaries:

1. **Power Loss During Configuration Save**: Handled by **dual-slot A/B NVS storage** (`cfg_a` / `cfg_b`). Each slot carries a monotonic sequence number and IEEE 802.3 CRC32. Writing updates the inactive slot first; if power cuts mid-write, the next boot validates CRC32 on both slots and cleanly restores the older intact slot.
2. **Power Loss While Pump Is Running**: Handled by the durable NVS **`ActiveSessionMarker`** written *before* pump activation is authorized. On reboot, the relay remains **OFF**, and the unfinished session is finalized as `INCOMPLETE`.
3. **Power Loss Between Session Finalization & Marker Clear**: Handled idempotently via `lastFinalizedSessionId` in NVS (`tv_saf`), preventing duplicate or contradictory session records.
4. **Power Loss Mid-Append to LittleFS Log**: Handled by `HistoricalLogFile::initAndRecover()`, which scans each segment frame-by-frame (`magic`, `payloadLength`, `crc32`), preserves every valid preceding record, and truncates **only** corrupted/partial trailing bytes without discarding valid history or formatting the filesystem.

---

## 2. Interrupted Pumping Session Recovery Flow

```mermaid
flowchart TD
    BOOT["ESP32 Power-On / Reset"] --> SAFE_OFF["1. Esp32Relay::initSafeOff() & forceOff()\n(GPIO25 = LOW Immediately)"]
    SAFE_OFF --> INIT_ST["2. StorageManager::init()\nInit NVS + Mount datafs (formatOnFail = FALSE)"]
    INIT_ST --> LOAD_SAF["3. Load PersistentSafetyMetadata (tv_saf)"]
    LOAD_SAF --> LOCK_CHK{"Safety Metadata\nCorrupted OR\nLockout Active?"}
    LOCK_CHK -- "Yes" --> RESTORE_LOCK["Restore/Enforce Conservative Lockout\nin SafetyManager (Pump Inhibited)"]
    LOCK_CHK -- "No" --> MARKER_CHK{"ActiveSessionMarker\nPresent in NVS?"}
    RESTORE_LOCK --> MARKER_CHK
    MARKER_CHK -- "No" --> READY["Normal Boot Complete\n(Relay Remains OFF)"]
    MARKER_CHK -- "Yes" --> IDEM{"marker.sessionId <=\nlastFinalizedSessionId?"}
    IDEM -- "Yes (Already Finalized)" --> CLEAR_ONLY["Clear Stale ActiveSessionMarker\n(Zero Duplicate Session Record)"]
    IDEM -- "No (Interrupted Mid-Run)" --> REC["Write INCOMPLETE PersistedPumpSession\n(interruptedByPowerLoss=true, durationKnown=false,\ntimingLearningEligible=false, volumetricEligible=false)"]
    REC --> ADV["Advance lastFinalizedSessionId\n& Clear ActiveSessionMarker"]
    ADV --> NOTIFY["Notify SafetyManager & SystemHealthMonitor\n(InterruptedSessionNotice, Relay Stays OFF)"]
    CLEAR_ONLY & NOTIFY --> READY
```

---

## 3. Filesystem Mount Failure Policy (`formatOnFail = false`)

If `LittleFsAdapter::mount()` fails on boot:
- TankView **NEVER** calls `LittleFS.format()` automatically.
- `StorageManager` sets `fsMounted = false`, `recoveryRequired = true`, and `lastError = StorageResult::RECOVERY_REQUIRED`.
- Device configuration, calibrations, and safety lockouts continue loading independently from NVS (`IKeyValueStore`).
- Core safety supervision and relay-OFF fail-safe enforcement remain 100% operational.
- `Storage Diagnostics` on the GLCD displays the mount error so a technician can inspect or perform an explicitly authorized recovery action.

---

## 4. Safety Metadata Corruption Policy

If NVS `tv_saf` (safety lockout metadata) exists but fails CRC32 validation or schema checks:
- TankView **never** assumes "clean / unlocked".
- `StorageManager` adopts a **conservative lockout state** (`lockoutActive = true`, `requiredRecovery = AUTHORIZED_RESET_REQUIRED`), keeping the pump safely inhibited until authorized inspection and reset.
