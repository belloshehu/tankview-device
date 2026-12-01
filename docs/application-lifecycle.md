# TankView 2.0 — Application Lifecycle & Readiness State Machine (Phase 14)

## 1. Deterministic 13-Stage Startup Sequence

`ApplicationCoordinator` (`lib/ResourceManagement/ApplicationCoordinator.h/.cpp`) tracks ordered startup milestones across `src/main.cpp` `setup()` and enforces fail-safe default OFF throughout initialization.

```mermaid
flowchart LR
    S0["0. Boot & Fail-Safe<br/>GPIO25 Relay OFF"] --> S1["1. HAL & Board Init<br/>GPIO / ADC / I2C"]
    S1 --> S2["2. Hardware Watchdog<br/>& Reset Reason"]
    S2 --> S3["3. StorageManager<br/>NVS + datafs + webui"]
    S3 --> S4["4. Configuration &<br/>Calibration Load"]
    S4 --> S5["5. SafetyManager &<br/>PumpController (OFF)"]
    S5 --> S6["6. SensorManager &<br/>Primary/Secondary Bind"]
    S6 --> S7["7. TimeService &<br/>Historical Repos"]
    S7 --> S8["8. PredictionEngine &<br/>ModelPersistence A/B"]
    S8 --> S9["9. Auth / RBAC /<br/>Session / Audit"]
    S9 --> S10["10. WiFiManager<br/>(STA / AP Provisioning)"]
    S10 --> S11["11. WebServer / API /<br/>WebSocket Hub"]
    S11 --> S12["12. Core 0 & Core 1<br/>FreeRTOS Tasks Running"]
```

## 2. Unified `SystemReadinessState`

`ApplicationCoordinator::evaluateReadiness()` computes a single deterministic readiness state exposed via `GET /api/v1/system/health` and `GET /api/v1/system/resources`:

| State | Meaning | Pump Control Impact |
|---|---|---|
| `BOOTING` | Initialization milestones still executing | Pump locked OFF |
| `SAFE_HOLD` | Uninitialized safety or hardware hold | Pump locked OFF |
| `DEGRADED_STORAGE` | NVS or LittleFS `datafs` mount/recovery degraded | Core 1 safety & sensing continue; persistence restricted |
| `DEGRADED_SENSOR` | Primary sensor unhealthy or fallback active | `SafetyManager` enforces sensor-loss policy |
| `DEGRADED_NETWORK` | Wi-Fi STA disconnected or AP fallback active | Full offline Core 1 autonomy preserved |
| `DEGRADED_RESOURCE` | `ResourceManager` in `PRESSURE_HIGH` or `PRESSURE_CRITICAL` | Non-critical exports/training throttled; Core 1 unaffected |
| `READY_STANDALONE` | `STANDALONE` operating profile active, healthy control plane | Full local physical control |
| `READY_LOCAL_WEB` | `LOCAL_WEB` profile active, HTTP/WS healthy | Full local control + offline dashboard |
| `READY_CONNECTED` | Reserved for Phase 15/19 (`MOBILE`/`CONNECTED`/`FULL`) | Currently unavailable (`501 PROFILE_UNAVAILABLE`) |
| `FAULT_LOCKOUT` | Critical latched safety fault | Pump forced OFF until authorized recovery |

## 3. Controlled Shutdown & Profile Transitions

- Changing `OperatingProfile` via `PUT /api/v1/system/profile` requires `admin` role + CSRF validation.
- Profile transitions **never** start the pump (`autoStartsPumpOnChange: false`) and preserve active safety lockouts.
- Unsupported future profiles (`MOBILE`, `CONNECTED`, `FULL`) are rejected deterministically with `HTTP 501 PROFILE_UNAVAILABLE` rather than partially enabling unimplemented stacks.
