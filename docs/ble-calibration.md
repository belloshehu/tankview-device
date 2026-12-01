# TankView 2.0 — BLE Sensor Calibration Workflows (Phase 15)

`BleConfigurationAdapter` exposes guided calibration operations (`MSG_CALIB_START_REQ`, `MSG_CALIB_SAMPLE_REQ`, `MSG_CALIB_PREVIEW_REQ`, `MSG_CALIB_COMMIT_REQ`, `MSG_CALIB_CANCEL_REQ`) for `FLOAT_SWITCH`, `RESISTIVE_REED`, and `PRESSURE_HX710`.

## Safety & Session Guarantees

- **RBAC Required**: Every calibration frame requires `PERM_SENSOR_CALIBRATE` (`ADMINISTRATOR` or `SERVICE_TECHNICIAN`).
- **Pump Inhibition**: `isCalibrationActive()` flags active calibration (`pumpInhibitedDuringCalibration = 1` in `MSG_CALIB_STATUS_RSP`).
- **No Auto-Restart**: `autoRestartAfterCommit` is strictly `0` — committing calibration never starts the pump automatically.
- **Timeout & Disconnect Safety**: Unfinished calibration sessions auto-cancel after `180 s` or immediately on client disconnect/logout (`cancelCalibrationOnDisconnect()`).
