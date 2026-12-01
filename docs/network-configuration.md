# TankView 2.0 — Network Configuration, Credential Persistence & Recovery (Phase 8)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 8 Implemented  
**Primary Implementation**: `lib/NetworkCredentials/NetworkConfiguration.h`, `NetworkConfigStore.h`, `NetworkConfigStore.cpp`

---

## 1. Persistent Configuration Schema (`NetworkConfiguration`, Schema `v1`)

Stored independently from operational sensor/pump configuration (`tv_cfg`), calibrations (`tv_cal`), safety lockouts (`tv_safe`), and learned models (`tv_pred`) inside dedicated NVS namespace **`tv_net`**:

| Field Group | Fields | Validation & Defaults |
|---|---|---|
| Schema & Revision | `schemaVersion = 1`, `networkConfigRevision` | Monotonic revision incremented on every saved change |
| Operating Mode & Policy | `operatingMode` (`STATION` default), `apPolicy` (`PROVISIONING_ONLY`), `autoReconnectEnabled = true`, `allowFirstBootProvisioning = true` | Prevents unrestricted fallback AP when credentials exist |
| Station Credentials | `hasStaCredentials`, `staSsid[33]`, `staPassword[65]`, `lastConnectedSsid[33]`, `lastSuccessfulChannel` | SSID `1..32 B` (no control chars); WPA2 pass `8..63 B` |
| SoftAP Parameters | `apIp = 192.168.4.1`, `apSubnet = 255.255.255.0`, `apChannel = 1`, `apMaxClients = 2`, `provisioningTimeoutSec = 600`, `provisioningIdleTimeoutSec = 300` | Bounds enforced on load and update |
| Static IP (`StaticIpConfig`) | `enabled = false`, `ip`, `gateway`, `subnet`, `dnsPrimary`, `dnsSecondary` | Default DHCP; validates non-zero IP/gateway/subnet when enabled |
| Discovery & Identity | `hostname[33]`, `deviceName[33]`, `mdnsEnabled = true` | Strict RFC-1123 hostname validation |
| Time Synchronization | `ntpEnabled = true`, `ntpServer1 = pool.ntp.org`, `ntpServer2 = time.nist.gov`, `timezoneOffsetMinutes = 0` | Configurable offset `-720..+840 min` (UTC stored internally; zero hardcoded country/region) |

Separately in NVS `tv_net/ap_sec`:
- Unique per-device 10-character CSPRNG WPA2-PSK provisioning AP secret (`ap_sec`), generated once via `esp_fill_random()` and preserved across ordinary network credential resets unless explicitly regenerated.

---

## 2. Dual-Slot A/B Atomic Persistence & Recovery Flow

To protect network credentials against power outages mid-write, `NetworkConfigStore` uses the same proven dual-slot A/B portable little-endian binary framing + IEEE 802.3 CRC32 design established in Phase 6 (`DeviceConfigStore`):

```mermaid
flowchart TD
    BOOT["Boot: NetworkConfigStore::load()"] --> READ["Read Slot A (tv_net/net_a)\n& Slot B (tv_net/net_b)"]
    READ --> VALID{"Validate Magic, Schema v1,\nLength & IEEE 802.3 CRC32"}
    VALID -- Both Valid --> NEWER["Select Slot With Higher Sequence Number\nVerify Field Bounds"]
    VALID -- Only Slot A Valid --> USEA["Recover From Slot A\nFlag corruptionDetected = true"]
    VALID -- Only Slot B Valid --> USEB["Recover From Slot B\nFlag corruptionDetected = true"]
    VALID -- Neither Valid / Empty --> DEFAULT["Apply Safe Unprovisioned Defaults\n(STATION, hasStaCredentials = false)\nNever Brick Boot or Trigger Pump Fault"]

    SAVE["Save New Config (After Verify-Before-Commit)"] --> SER["Serialize Portable Little-Endian Binary\n+ Increment Sequence + Append CRC32"]
    SER --> ALT["Write Strictly to Inactive Alternate Slot\n(Never Overwrite Last Known Good Slot In-Place)"]
    ALT --> DONE["Commit Complete — Power-Loss Safe"]
```

---

## 3. Selective Network-Only Reset (`resetNetworkConfiguration()`)

Resetting network configuration (via GLCD `Connectivity -> Reset network` with `Cancel`-default confirmation, or via authorized provisioning API) clears **only** the `tv_net` slots (`net_a`, `net_b`) and restores unprovisioned defaults:

| Subsystem / Namespace | Affected by Network Reset? | Behavior |
|---|---|---|
| Wi-Fi Credentials & Network Config (`tv_net`) | **Yes — Cleared** | Restores unprovisioned defaults, stops STA, clears saved SSID/password |
| Sensor Selection & Pump Config (`tv_cfg`) | **Preserved** | Primary/secondary sensor & pump mode untouched |
| Sensor Calibrations (`tv_cal`) | **Preserved** | Float, Reed, and HX710B calibrations untouched |
| Critical Safety Lockouts (`tv_safe`) | **Preserved** | Active critical lockout & `GPIO25` safe-OFF untouched |
| Historical Logs & Statistics (`datafs` / `tv_stat`) | **Preserved** | Pumping sessions, fault history, and totals untouched |
| Learned Predictive Models (`/models/`, `tv_pred`) | **Preserved** | Learned fill duration/rate/float/consumption models untouched |

---

## 4. Honest Storage-At-Rest Security Disclosure

> [!WARNING]
> **Unencrypted NVS Limitation Until Manufacturing Provisioning**:
> Per `AGENTS.md` Rule 19, Phase 8 does **not** burn ESP32 Flash Encryption or NVS Encryption eFuses (irreversible hardware operations requiring explicit written production approval). Consequently, Wi-Fi credentials persisted in NVS `tv_net` are integrity-protected (CRC32) and hidden from all logs/telemetry/UI, **but are NOT encrypted at rest against physical SPI flash readout** until ESP-IDF NVS Encryption + Flash Encryption are enabled in Phase 17/20 production manufacturing.
