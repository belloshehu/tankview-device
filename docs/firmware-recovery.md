# TankView 2.0 — Restricted Device Recovery Mode & USB Recovery

## 1. Recovery Mode Triggers (`FirmwareRecoveryManager`)
TankView enters Restricted Recovery Mode automatically on:
- `REC_BOOT_LOOP`: `>= 3` consecutive incomplete boots (`tv_ota/boot_fail >= 3`)
- `REC_CONFIG_CORRUPTED`: unrecoverable config corruption or incompatible future schema after rollback without backup
- `REC_STORAGE_INIT_FAILED`: critical NVS/LittleFS failure
- `REC_AUTH_CORRUPTED`: dual-slot `tv_auth` corruption
- `REC_BOOT_VALIDATION_FAILED`: failed OTA boot validation when rollback is unavailable
- `REC_RESOURCE_EXHAUSTION` or `REC_MANUAL_BUTTON_CHORD`

## 2. Recovery Mode Guarantees
- **Pump Hard-Inhibited OFF**: Calls `SafetyManager::setMaintenanceInhibit(true)` and `PumpController::enterMaintenanceInhibit("recovery_mode")`. Pump actuation is impossible in Recovery Mode.
- **Optional Services Disabled**: BLE, background prediction training, and non-essential writes are suspended to maximize heap stability.
- **No Auto-Format / No Unrestricted Admin**: LittleFS (`datafs` / `webui`) is never automatically formatted, and administrative/recovery actions still require physical authorization (`PHYS_OP_CORRUPTION_RECOVERY` / `PHYS_OP_FACTORY_RESET`).
- **GLCD & API Visibility**: Renders dedicated `MenuView::RECOVERY_MODE` (`Pump LOCKED OFF`, reason, boot fail count) while still yielding to `CRITICAL_FAULT_ALERT` if an active critical safety fault occurs.

## 3. Authorized USB Recovery Procedure (`esptool.py`)
Always use explicit `partitions/tankview_4mb.csv` offsets (never default PlatformIO `0x10000` offset, which corrupts NVS):

```bash
esptool.py --chip esp32 --port <PORT> --baud 230400 --before default_reset --after hard_reset write_flash -z \
  --flash_mode dio --flash_freq 40m --flash_size 4MB \
  0x1000 factory/bootloader.bin \
  0x8000 factory/partitions.bin \
  0x20000 factory/firmware.bin \
  0x360000 factory/webui.bin
```

Verify SHA-256 sums against `factory/SHA256SUMS.txt` first. Omitting `erase_flash` preserves NVS (`0x9000`) and `datafs` (`0x390000`).
