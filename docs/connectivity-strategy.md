# TankView 2.0 — Production Connectivity Strategy

**Organization**: Sightek Nigeria Limited  
**Target Hardware**: ESP32-WROOM-32 (`ESP32-D0WD-V3 rev 3.1`, `4 MiB` Flash, `0 B` PSRAM)  
**Branch / Release**: `phase18-prod-opt` (`v2.0.0-p18`)

---

## 1. Mandatory Offline-First Mandate
- TankView 2.0 operates **100% autonomously without internet access**. Automatic/manual pump control, sensor acquisition, safety lockouts, GLCD monitoring, and local Wi-Fi/BLE control never depend on external servers or CDNs.
- No Firebase or cloud client dependency is linked in Phase 18 (`ENABLE_FIREBASE=0`).

## 2. Five-Mode Production Connectivity Architecture (Standalone AP First-Class)
SoftAP mode is **not restricted to Wi-Fi provisioning**. TankView 2.0 supports five persisted connectivity modes selectable from both the GLCD two-button UI (`Connectivity -> Wi-Fi mode / Direct AP info / Toggle Direct AP`) and the authorized REST API / Dashboard (`PUT /api/v1/network/mode`):

| Mode | Firmware Enum / Profile | Active Services | Memory & Safety Policy |
|---|---|---|---|
| **Wi-Fi OFF** | `WIFI_DISABLED` | Radio OFF, HTTPS/HTTP OFF, mDNS OFF, NTP OFF | Reclaims Wi-Fi + HTTP/TLS DRAM; Core 1 safety/pump/sensing/GLCD unaffected |
| **Standalone AP** *(Factory Default)* | `ACCESS_POINT` (`AP_LOCAL_ACTIVE`) | WPA2 SoftAP (`TankView-<ID>` @ `192.168.4.1`), HTTPS (`443`), mDNS (`tankview-<id>.local`), WS (`/ws/v1`); STA & NTP OFF | Direct smartphone/PC dashboard & authorized REST API with zero router/internet; **no wildcard DNS hijack** so iOS/Android do not trap browsers in a CNA webview |
| **Station (STA)** | `STATION` | Router/MiFi STA, HTTPS (`443`), mDNS, optional NTP; SoftAP OFF | Bounded exponential backoff (`5 s .. 300 s`) + 3 s silent link reconciliation |
| **AP + Station** | `AP_STATION` (`EXPLICIT_LOCAL_AP`) | Both WPA2 SoftAP (`192.168.4.1`) and STA, HTTPS (`443`), mDNS | **Resource-gated** (`FreeHeap >= 48 KiB`, `Pressure <= ELEVATED`, BLE OFF); `503 RESOURCE_RESTRICTED` if budget unmet |
| **Bluetooth LE** | `OperatingProfile::MOBILE` (`prod_connected` only) | Single-client NimBLE GATT (`ENABLE_BLE=1`); Wi-Fi & HTTPS OFF | Mutually exclusive boot radio (`tv_prof/boot_mode`) on `0 B` PSRAM |

### Security & Offline Controls Across All Modes
| Capability | Implementation | Security & Reliability Controls |
|---|---|---|
| Standalone Direct AP | `WiFiManager` + `NetworkConfigStore` (Core 0 `NetworkTask`) | Unique per-device 10-char CSPRNG WPA2-PSK key (`tv_net/ap_sec`, shown **ONLY** on physical GLCD, never in REST/WS/Serial); `https://192.168.4.1` + `https://tankview-<id>.local` |
| TLS Socket Concurrency | `TLS_MAX_CONCURRENT_SOCKETS = 2` (`prod_wifi`, `ENABLE_BLE=0`) / `1` (`prod_connected`) | Enables parallel WSS + REST/asset fetches on Android/iOS browsers within `103 KiB` idle `prod_wifi` heap |
| Secure Provisioning | GLCD → `Connectivity` → `Start provision` (`ProvisioningManager` + `CaptivePortal`) | Time-limited (`600 s` abs / `300 s` idle), catch-all `404` -> `http://192.168.4.1/` redirect, `X-Portal-Token`, rate-limited, one-click `/api/prov/local-ap` handoff |
| Local Discovery | `MdnsService` (`tankview-<id>.local`) | Active in both STA and Standalone AP / AP+STA modes; advertises `_https._tcp` (`443`) when TLS active |
| Scoped Network Reset | `FactoryResetManager::RESET_NETWORK` & GLCD `Reset Wi-Fi?` | Resets `tv_net` ONLY (returns to Standalone AP on next boot); preserves sensors, calibrations, auth, history, `tv_mfg`, and safety lockouts |

## 3. Bluetooth Low Energy (BLE) Optimization & Coexistence Strategy
Physical bench testing on `TV-035DEC` (`0 B` PSRAM) established a decisive hardware constraint:
- `esp_https_server` (mbedTLS TLS 1.2) requires **`~42–46 KiB` peak internal DRAM** during ECDHE handshakes (`~34 KiB` steady state per active TLS socket).
- Retaining BLE controller DRAM (`~28–34 KiB`) alongside active Wi-Fi + HTTPS reduced idle HTTPS free heap to `22,004 B`, causing `MBEDTLS_ERR_SSL_ALLOC_FAILED (-0x7F00)` (`HW-DEF-05`).
- Releasing full Bluetooth controller DRAM (`esp_bt_controller_mem_release(ESP_BT_MODE_BTDM)`) when booting in `LOCAL_WEB` raised idle HTTPS heap to **`60,296 B`** (`LargestBlock = 59,380 B`, `Frag = 2%`) and made live TLS 1.2 pass cleanly (`MinHeap = 7,188 B`, `0` leaks).

### Selectable Boot-Mode Radio Policy (`esp32dev_prod_connected`)
- **Single-client NimBLE (`ENABLE_BLE=1`)**: Peripheral-only (`CENTRAL`/`OBSERVER` disabled), `BLE_MAX_CONNECTIONS=1`, `BLE_MAX_BONDS=4`, Core 0 pinned, Classic BT permanently released, NimBLE logs disabled, compact binary protocol (`<= 512 B` payloads, MTU `23..247`), LESC MITM 6-digit GLCD passkey + RBAC session.
- **Mutually Exclusive Radio Profiles (`tv_prof/boot_mode`)**:
  - **`LOCAL_WEB` (Default)**: Releases `ESP_BT_MODE_BTDM` at boot; runs Wi-Fi STA/AP + HTTPS TLS 1.2 (`443`) + lightweight WebSocket (`<= 2` clients).
  - **`MOBILE`**: Releases `ESP_BT_MODE_CLASSIC_BT` only; boots NimBLE with full controller SRAM while Wi-Fi HTTP/HTTPS stays off.
  - **`STANDALONE`**: All radios off; deterministic offline pumping & GLCD only.
  - **`FULL` (Concurrent Wi-Fi HTTPS + BLE)**: **Disabled (`501 PROFILE_UNAVAILABLE`)** on `0 B` PSRAM hardware based on measured physical silicon memory limits.
- **Zero Control Interruption**: Switching profiles never bypasses `SafetyManager` or auto-starts `PumpController`; Core 1 `ControlSafetyTask` runs uninterrupted.

## 4. Production Profile Selection Guidance
- **`esp32dev_prod_wifi` (`ENABLE_BLE=0`)**: Recommended primary commercial release candidate for Wi-Fi-first domestic deployments — excludes `NimBLE-Arduino`, `lib/Ble`, and BT controller blobs (`1,340,665 B` = `78.68%` of `app0`, **`354.76 KiB` free**, `96,748 B` static DRAM = `29.53%`).
- **`esp32dev_prod_connected` (`ENABLE_BLE=1`)**: Recommended when field smartphone BLE commissioning is required, using the mutually exclusive `LOCAL_WEB` / `MOBILE` boot-mode policy (`1,607,421 B` = `94.34%` of `app0`, `111,464 B` static DRAM = `34.02%`).

## 5. Phase 18.1 Domestic Direct-Connect Flow
- Factory-default devices boot directly into password-protected **Standalone AP** (`TankView-<ID>` @ `https://192.168.4.1`) with a unique per-device 10-character CSPRNG WPA2 passphrase shown only on the GLCD / printed label.
- Opening `https://192.168.4.1` loads the **Public Home** dashboard immediately with zero login wall.
- The optional **6-Step Guided Setup Wizard** (`/wizard`) lets homeowners optionally connect to their home Wi-Fi router in Step 6 or skip straight to Standalone Direct Wi-Fi — no router or internet connection is ever required.
