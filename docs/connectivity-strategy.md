# TankView 2.0 — Production Connectivity Strategy

**Organization**: Sightek Nigeria Limited  
**Target Hardware**: ESP32-WROOM-32 (`ESP32-D0WD-V3 rev 3.1`, `4 MiB` Flash, `0 B` PSRAM)  
**Branch / Release**: `phase18-prod-opt` (`v2.0.0-p18`)

---

## 1. Mandatory Offline-First Mandate
- TankView 2.0 operates **100% autonomously without internet access**. Automatic/manual pump control, sensor acquisition, safety lockouts, GLCD monitoring, and local Wi-Fi/BLE control never depend on external servers or CDNs.
- No Firebase or cloud client dependency is linked in Phase 18 (`ENABLE_FIREBASE=0`).

## 2. Mandatory Wi-Fi Capabilities (All Production Profiles)
| Capability | Implementation | Security & Reliability Controls |
|---|---|---|
| Wi-Fi Station (STA) Mode | `Esp32WiFiDriver` + `WiFiManager` (Core 0 `NetworkTask`) | Home routers & external 4G MiFi routers (verified on `MTN_4G_854DDB`, ch 11, `-46..-64 dBm`) |
| Wi-Fi Access Point (AP) Mode | WPA2-PSK per-device unique 10-char CSPRNG passphrase (`tv_net/ap_sec`) | **No open/unrestricted hotspot**; direct smartphone connection (`192.168.4.1`) |
| Secure Provisioning | GLCD + `SW1`/`SW2` → `Connectivity` → `Start provision` (`ProvisioningManager` + `CaptivePortal`) | Time-limited (`600 s` abs / `300 s` idle), `X-Portal-Token`, rate-limited, no long password entry on 2-button GLCD |
| Automatic Reconnection | Bounded exponential backoff (`5 s .. 300 s`) + `EVT_STA_LOST_IP` + 3 s silent link reconciliation | `stopSoftApPreservingSta()` prevents channel-6 AP teardown from dropping active STA link |
| Local Discovery | `MdnsService` (`tankview-<id>.local`) | Advertises `_https._tcp` (port `443`) when TLS active, `_http._tcp` (port `80`) otherwise |
| Scoped Network Reset | `FactoryResetManager::RESET_NETWORK` & GLCD `Reset Wi-Fi?` | Erases `tv_net` STA credentials/hostname ONLY; preserves sensors, calibrations, auth, history, `tv_mfg`, and safety lockouts |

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
- **`esp32dev_prod_wifi` (`ENABLE_BLE=0`)**: Recommended primary commercial release candidate for Wi-Fi-first deployments — excludes `NimBLE-Arduino`, `lib/Ble`, and BT controller blobs (`1,304.94 KiB` `.bin` = `78.42%` of `app0`, **`359.06 KiB` free**, `96,252 B` static DRAM = `29.4%`).
- **`esp32dev_prod_connected` (`ENABLE_BLE=1`)**: Recommended when field smartphone BLE commissioning is required, using the mutually exclusive `LOCAL_WEB` / `MOBILE` boot-mode policy.
