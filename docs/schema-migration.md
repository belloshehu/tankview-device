# TankView 2.0 — Schema Versioning & Migration Policy (Phase 6)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 6 Implemented  
**Primary Implementation**: `lib/StorageManager/SchemaVersions.h`, `lib/ConfigurationStorage/DeviceConfigStore.cpp`

---

## 1. Independent Per-Domain Schema Versions

Rather than tying all storage formats to one fragile global version number, TankView 2.0 maintains independent schema versions in `lib/StorageManager/SchemaVersions.h`:

| Domain | Constant | Current Version | Backend / Key |
|---|---|---:|---|
| Device Configuration | `kDeviceConfigSchemaVersion` | `2` (migrates `1 -> 2`) | NVS `tv_cfg` (`cfg_a` / `cfg_b`) |
| Sensor Calibration | `kCalibrationSchemaVersion` | `1` | NVS `tv_cal` (`cal_flt`, `cal_reed`, `cal_pres`) |
| Safety Metadata | `kSafetyMetaSchemaVersion` | `1` | NVS `tv_saf` (`saf_meta`) |
| Operational Statistics | `kStatsSchemaVersion` | `1` | NVS `tv_stat` (`op_stats`) |
| Pump Session Record | `kPumpSessionSchemaVersion` | `1` | LittleFS `/history/sessions/` |
| Water-Level Record | `kWaterLevelSchemaVersion` | `1` | LittleFS `/history/levels/` |
| Float Transition Record | `kFloatTransitionSchemaVersion` | `1` | LittleFS `/history/float-transitions/` |
| Consumption Observation | `kConsumptionObsSchemaVersion` | `1` | LittleFS `/history/observations/` |
| Fault Record | `kFaultRecordSchemaVersion` | `1` | LittleFS `/history/faults/` |
| Safety Event Record | `kSafetyEventSchemaVersion` | `1` | LittleFS `/history/safety-events/` |

---

## 2. Phase 4/5 (`v1`) to Phase 6 (`v2`) Configuration Migration

Phase 4/5 persisted `PersistedSystemConfig` (`schemaVersion = 1`, magic `0x54563230` `"TV20"`) under NVS namespace `"tankview_cfg"`, key `"sys_cfg_v1"`.

During `DeviceConfigStore::load()`:
1. First attempts to load and validate dual-slot `v2` records (`tv_cfg/cfg_a` and `tv_cfg/cfg_b`), selecting the valid slot with the highest monotonic sequence number.
2. If neither `v2` slot exists, checks for a legacy Phase 4/5 `v1` blob (`tankview_cfg/sys_cfg_v1`).
3. If a valid CRC32-verified `v1` blob is found, `DeviceConfigStore` migrates all user settings — **explicitly preserving the user's selected primary & secondary sensors, float switch arrangement, tank geometry, pump thresholds, and safety policy** — populates new Phase 6 defaults (display contrast/sleep, buzzer/LED preferences), saves the migrated record atomically to `tv_cfg/cfg_a`, and sets `ConfigLoadReport::migratedFromV1 = true`.
4. Only if **no** valid `v2` or `v1` record exists (fresh device) are factory defaults (`FLOAT_SWITCH` primary, `NONE` secondary, `PumpMode::OFF`) applied.

---

## 3. Unsupported Future Schema Handling

If firmware encounters a record whose `schemaVersion` is newer than supported (e.g., after an OTA firmware rollback):
- Returns `StorageResult::UNSUPPORTED_SCHEMA`.
- **Never** silently misinterprets unknown binary layouts as valid data and **never** deletes/formats the underlying partition automatically.
- For configuration, falls back safely to in-memory safe-OFF defaults while raising `CORRUPTED_RECORD` / `UNSUPPORTED_SCHEMA` diagnostics.
- For historical logs, skips only the unsupported frame while continuing to read compatible records.
