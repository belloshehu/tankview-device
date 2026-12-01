# TankView 2.0 — BLE Message Format Reference (Phase 15)

See [ble-protocol.md](ble-protocol.md) for the two-layer binary envelope, byte order (`little-endian`), and unknown sentinels (`0xFFFF`, `0xFFFFFFFF`, `-32768`).

## Key Logical Message Payloads (`BleMsgType`)

- **`0x03 AUTH_LOGIN_REQ`**: `str(username <= 23)` + `str(password <= 64)` (encrypted LESC link mandatory; password buffer zeroed via `CryptoRng::secureZero` immediately after verification).
- **`0x04 AUTH_LOGIN_RSP`**: `u8(role)` + `u32(permissionMask)` + `u32(sessionTtlSec)` + `str(username)`.
- **`0x11 SUB_UPDATE_REQ`**: `u16(subscriptionBitmask & 0x00FF)`.
- **`0x20 TELEMETRY_LIVE` (`32 B` fixed)**: `u8(primarySensor)`, `u8(secondarySensor)`, `u8(sensorHealth)`, `u8(sourceTag)`, `u16(levelDeciPct | 0xFFFF)`, `u32(volDeciLiters | 0xFFFFFFFF)`, `u16(uncertaintyDeciPct | 0xFFFF)`, `u8(floatState)`, `u8(pumpState)`, `u8(operatingMode)`, `u8(flags: relay|fb|verified|lockout)`, `u32(currentRunSec)`, `u32(configRev)`, `u32(snapshotRev)`, `u32(uptimeSec)`.
- **`0x30 COMMAND_REQ`**: `u8(GatewayCommandType)` + `u32(expectedConfigRev)` + `u32(ttlSec)` + `u32(paramA)` + `u8(paramB)` + `str(dedupKey <= 23)`.
- **`0x31 COMMAND_RESULT`**: `u32(numericId)` + `u8(GatewayCommandState)` + `u8(BleErrorCode)` + `str(commandId)` + `str(detail)`.
- **`0x41 CONFIG_SNAPSHOT_RSP`**: `u32(configRev)` + sensor/float/tank/pump bounds + `u8(installationVerified)`.
- **`0x50 HISTORY_START_REQ`**: `u8(recordType 1..8)` + `u32(startCursor)` + `u16(maxRecords <= 24)`.
- **`0x64 WIFI_PROV_SET_REQ`**: `str(ssid <= 32)` + `str(password <= 64)` (encrypted + `PERM_NETWORK_CONFIGURE` required; never echoed back).
