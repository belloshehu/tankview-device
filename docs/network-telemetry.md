# TankView 2.0 — Network Telemetry & Diagnostics Specification (Phase 8)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 8 Implemented (Zero-Secret Immutable Copy Snapshot)  
**Primary Implementation**: `lib/WiFiManager/WiFiTypes.h`, `lib/TaskManagement/InterCoreCommunication.h`

---

## 1. Zero-Secret `NetworkTelemetrySnapshot`

Published copy-only from Core 0 `NetworkTask` into `InterCoreHub` so `DisplayUiTask` (GLCD), serial diagnostics, and future Phase 9 REST/WebSocket endpoints can read network health concurrently **without** holding `WiFiManager` locks and **without** ever accessing credentials.

### Snapshot Fields

| Category | Fields | Notes |
|---|---|---|
| **Identity** | `deviceId[16]`, `hostname[33]`, `apSsid[33]` | Public identifiers only |
| **Mode & States** | `operatingMode`, `networkState`, `staState`, `apState`, `availability` | Orthogonal STA/AP + 7-level availability |
| **STA Link** | `connectedSsid[33]`, `staIp`, `gatewayIp`, `subnetMask`, `dnsPrimary`, `rssiDbm`, `staChannel` | Valid only when `staState == STA_CONNECTED` |
| **SoftAP & Provisioning** | `apIp`, `apClientCount`, `provisioningActive`, `provisioningRemainingSec`, `provisioningStage` | **NEVER contains AP password or session token** |
| **Reconnection & Scan** | `reconnectCount`, `consecutiveFailures`, `authFailureHalted`, `lastDisconnectReason`, `scanStatus`, `cachedScanCount` | Diagnostics for GLCD & Phase 9 API |
| **Discovery & Time Sync** | `mdnsActive`, `activeMdnsHostname[36]`, `timeValidity`, `lastTimeSyncEpochSec`, `timeSyncAgeSec`, `timezoneOffsetMinutes` | Honest unsynchronized vs. synced reporting |
| **Snapshot Metadata** | `snapshotSequence`, `updatedAtMs`, `connectedUptimeSec` | Monotonic sequence & rollover-safe uptime |

> [!CAUTION]
> **Hard Security Invariant (Unit-Test Enforced)**:
> `NetworkTelemetrySnapshot` MUST NEVER contain `staPassword`, `activeApPassword`, or `sessionToken`. `test_network_safety_and_glcd` performs a raw byte scan across the entire `sizeof(NetworkTelemetrySnapshot)` buffer to guarantee zero credential leakage.

---

## 2. Structured Network Events (`NetworkEvent`, Queue Depth `16`)

Bounded ring/FreeRTOS queue emitting non-blocking transition events for diagnostics and Phase 9 WebSocket push:
`EVT_WIFI_ENABLED`, `EVT_WIFI_DISABLED`, `EVT_STA_CONNECTED`, `EVT_STA_GOT_IP`, `EVT_STA_DISCONNECTED`, `EVT_STA_AUTH_FAILED`, `EVT_AP_STARTED`, `EVT_AP_STOPPED`, `EVT_AP_CLIENT_CONNECTED`, `EVT_AP_CLIENT_DISCONNECTED`, `EVT_SCAN_COMPLETE`, `EVT_PROVISIONING_STARTED`, `EVT_PROVISIONING_COMPLETED`, `EVT_PROVISIONING_TIMEOUT`, `EVT_NTP_SYNCED`, `EVT_NETWORK_RESET`.
