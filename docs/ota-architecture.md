# TankView 2.0 — Firmware Update Architecture (`lib/FirmwareUpdate/`)

## 1. Module Responsibilities (Zero Extra FreeRTOS Tasks)

| Module | File | Responsibility |
|---|---|---|
| `FirmwareUpdateManager` | `lib/FirmwareUpdate/FirmwareUpdateManager.*` | Single lifecycle owner across all 15 explicit states; runs on Core 0 (`NetworkTask` + `httpd` streaming callback). |
| `FirmwareManifestValidator` | `lib/FirmwareUpdate/FirmwareManifestValidator.*` | Zero-heap JSON manifest parser, product/hwRev/slot/schema/channel checks, and NVS `tv_ota/min_sec` anti-downgrade floor. |
| `FirmwareSignatureVerifier` | `lib/FirmwareUpdate/FirmwareSignatureVerifier.*` | Streaming `mbedtls_sha256` + ECDSA P-256 (`secp256r1`) manifest signature verification with strict dev/prod key separation. |
| `IOtaPartitionAdapter` / `Esp32OtaPartitionAdapter` | `lib/FirmwareUpdate/UpdateTransportAdapter.h`, `Esp32OtaPartitionAdapter.*` | Progressive sector-erase inactive-slot writer (`OTA_WITH_SEQUENTIAL_WRITES`), commit, pending-verify confirm, rollback, plus future Phase 19 `IRemoteUpdateClient` interface. |
| `UpdateSafetyPolicy` | `lib/FirmwareUpdate/UpdateSafetyPolicy.*` | Coordinates `PumpController::enterMaintenanceInhibit()`, `SafetyManager::setMaintenanceInhibit()`, `ResourceManager` heap/block admission, and optional service shedding (BLE/WS). |
| `UpdateProgressManager` | `lib/FirmwareUpdate/UpdateProgressManager.*` | Bounded byte/percent progress tracking, pre-commit cancellation window, and throttled notifications. |
| `BootValidationManager` | `lib/FirmwareUpdate/BootValidationManager.*` | Post-OTA offline boot validation (config, HAL, Safety, Pump relay OFF, Storage, Core 1 health, TWDT, heap) and crash-loop counter (`tv_ota/boot_fail`). |
| `FirmwareRecoveryManager` | `lib/FirmwareUpdate/FirmwareRecoveryManager.*` | Restricted recovery mode keeping pump hard-inhibited OFF, disabling optional services, requiring physical auth to exit, never auto-formatting LittleFS. |

## 2. Lifecycle State Machine (15 States)

```mermaid
stateDiagram-v2
    [*] --> IDLE
    IDLE --> CHECKING
    CHECKING --> UPDATE_AVAILABLE
    UPDATE_AVAILABLE --> AUTHORIZATION_REQUIRED
    AUTHORIZATION_REQUIRED --> PREPARING: Admin + PHYS_OP_FIRMWARE_UPDATE
    PREPARING --> DOWNLOADING: Pump OFF + Heap OK + Inactive Slot Open
    DOWNLOADING --> IDLE: Cancel Before Commit
    DOWNLOADING --> VERIFYING: All Bytes Streamed
    VERIFYING --> READY_TO_REBOOT: SHA-256 + ECDSA P-256 + Config Backup + Commit
    READY_TO_REBOOT --> REBOOTING: Admin Reboot Command
    REBOOTING --> VALIDATING_BOOT: Boot Into New Slot (PENDING_VERIFY)
    VALIDATING_BOOT --> COMPLETED: 10s Healthy Core 1 Run -> Mark Valid
    VALIDATING_BOOT --> ROLLBACK_REQUIRED: Critical Failure
    ROLLBACK_REQUIRED --> ROLLED_BACK: esp_ota_mark_app_invalid_rollback_and_reboot
    PREPARING --> FAILED
    DOWNLOADING --> FAILED
    VERIFYING --> FAILED
    FAILED --> RECOVERY_REQUIRED: Persistent / Boot-Loop Fault
```
