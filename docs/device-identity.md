# TankView 2.0 — Device Identity Specification (Phase 8)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 8 Implemented  
**Primary Implementation**: `lib/DeviceIdentity/DeviceIdentity.h`, `DeviceIdentity.cpp`

---

## 1. Stable MAC-Derived Device Identity

`DeviceIdentityService` derives deterministic, human-readable identifiers from the ESP32 factory base MAC (`esp_efuse_mac_get_default()` on `esp32dev`; deterministic configurable MAC `24:6F:28:8F:32:A1` on `[env:native]`):

| Identifier | Example Format | Source | Usage |
|---|---|---|---|
| **Device ID** (`deviceId`) | `TV-8F32A1` | Last 3 bytes of base MAC (uppercase hex) | GLCD status, provisioning portal, diagnostics, telemetry |
| **Default Hostname** (`defaultHostname`) | `tankview-8f32a1` | Last 3 bytes of base MAC (lowercase hex) | DHCP hostname & mDNS (`tankview-8f32a1.local`) |
| **Provisioning AP SSID** (`apSsid`) | `TankView-8F32A1` | Last 3 bytes of base MAC (uppercase hex) | SoftAP broadcast name during provisioning / local AP |
| **Custom Hostname** (`hostname`) | e.g. `overhead-tank-1` | Optional user override persisted in `tv_net` | Validated strictly against RFC-1123 (`a-z`, `0-9`, `-`, length `1..32`, no leading/trailing `-`) |
| **Friendly Device Name** (`deviceName`) | `TankView-8F32A1` | Optional user display label | Local UI & future dashboard header |
| **Firmware / Hardware** | `2.0.0-p8` / `TankView-V2` | `include/version.h` | Diagnostics, Phase 9 `/api/system/info`, Phase 17 OTA |
| **Cloud Registration ID** (`cloudRegistrationId`) | Empty (Phase 8) | Reserved hook | Phase 19 Firebase / cloud device binding |

---

## 2. Security Rule: Identity Is Public, Never a Secret

> [!IMPORTANT]
> The MAC address, `deviceId`, `hostname`, and `apSsid` are broadcast openly on Wi-Fi beacons, ARP, DHCP, and mDNS. They are **never** used as authentication tokens, session keys, or password seeds. All provisioning passwords and session tokens are generated exclusively from hardware CSPRNG (`esp_fill_random()`).


---

## Phase 17 Consolidation: Manufacturing Identity & Cloud Readiness (2026-12-05)

- Extended `DeviceIdentityInfo` (`lib/DeviceIdentity/DeviceIdentity.{h,cpp}`) with `productModel`, `serialNumber` (immutable NVS `tv_mfg/serial`, preserved across all factory resets), `manufacturingBatch` (`tv_mfg/batch`), `buildId`, `gitCommit`, `releaseChannel`, `securityVersion`, `configSchemaVersion`, `storageSchemaVersion`, and `bleProtocolVersion`.
- Separated public hardware identity (`deviceId` / MAC / `serialNumber` — **never** used as authentication secrets) from future Phase 19 cloud binding via `CloudIdentityReadiness` (`claimed`, `claimEpoch`, `cloudRegistrationId` empty until claimed, `attestationFingerprint`).
- Ownership transfer and full factory reset call `DeviceIdentityService::clearCloudClaim(&gKvStore)`, advancing `claimEpoch` cleanly without implementing Firebase registration in Phase 17.
