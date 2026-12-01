# TankView 2.0 — Centralized BLE UUID Registry (Phase 15)

All custom TankView 2.0 128-bit UUIDs are fixed constants in `lib/Ble/BleUuidRegistry.h` and mirrored verbatim in `mobile-ble-reference/src/uuids.ts`. **UUIDs are never randomly regenerated between firmware builds.**

**Base Namespace**: `7a6bXXXX-8e4c-4d91-9b3e-010203040500`

| Constant | UUID | Kind | Purpose |
|---|---|---|---|
| `SVC_DEVICE_INFO` | `0000180a-0000-1000-8000-00805f9b34fb` (`180A`) | Service | Standard Bluetooth SIG Device Information |
| `CHR_MANUFACTURER_NAME` | `00002a29-0000-1000-8000-00805f9b34fb` (`2A29`) | Char | `"Sightek Nigeria Ltd"` |
| `CHR_MODEL_NUMBER` | `00002a24-0000-1000-8000-00805f9b34fb` (`2A24`) | Char | `"TankView 2.0"` |
| `CHR_SERIAL_NUMBER` | `00002a25-0000-1000-8000-00805f9b34fb` (`2A25`) | Char | Stable `deviceId` (e.g. `TV-8F32A1`, NOT an auth secret) |
| `CHR_HARDWARE_REV` | `00002a27-0000-1000-8000-00805f9b34fb` (`2A27`) | Char | `"V2"` |
| `CHR_FIRMWARE_REV` | `00002a26-0000-1000-8000-00805f9b34fb` (`2A26`) | Char | Firmware semantic version |
| `CHR_TANKVIEW_DISCOVERY` | `7a6b0001-8e4c-4d91-9b3e-010203040500` | Char | Binary protocol versions, capability mask, supported profiles |
| `SVC_TELEMETRY` | `7a6b0100-8e4c-4d91-9b3e-010203040500` | Service | **Primary advertised TankView service UUID** |
| `CHR_TELEMETRY_NOTIFY` | `7a6b0101-8e4c-4d91-9b3e-010203040500` | Char | Live sensor, pump, prediction, network & diagnostics notifications |
| `CHR_EVENT_INDICATE` | `7a6b0102-8e4c-4d91-9b3e-010203040500` | Char | Critical safety, fault & config-revision indications |
| `CHR_SUB_CONTROL` | `7a6b0103-8e4c-4d91-9b3e-010203040500` | Char | Telemetry subscription bitmask & authoritative snapshot resync |
| `SVC_CONTROL` | `7a6b0200-8e4c-4d91-9b3e-010203040500` | Service | Authorized commands, config, calibration & Wi-Fi provisioning |
| `CHR_CONTROL_RX` | `7a6b0201-8e4c-4d91-9b3e-010203040500` | Char | Encrypted + authenticated write-with-response input |
| `CHR_CONTROL_RESULT_IND` | `7a6b0202-8e4c-4d91-9b3e-010203040500` | Char | Asynchronous command, config, calibration & Wi-Fi results |
| `SVC_HISTORY` | `7a6b0300-8e4c-4d91-9b3e-010203040500` | Service | Single active bounded paginated historical transfer |
| `CHR_HISTORY_CTRL` | `7a6b0301-8e4c-4d91-9b3e-010203040500` | Char | Start / cancel historical cursor transfer |
| `CHR_HISTORY_DATA` | `7a6b0302-8e4c-4d91-9b3e-010203040500` | Char | Incremental paginated record chunk notifications |
| `SVC_SECURITY` | `7a6b0400-8e4c-4d91-9b3e-010203040500` | Service | Application-level RBAC login, session & bond management |
| `CHR_SECURITY_RX` | `7a6b0401-8e4c-4d91-9b3e-010203040500` | Char | Challenge, login, logout, bond list & bond revoke requests |
| `CHR_SECURITY_RSP_IND` | `7a6b0402-8e4c-4d91-9b3e-010203040500` | Char | Security responses & structured error indications |
