# TankView 2.0 — Production Known Limitations & Deployment Constraints (Phase 18)

**Organization**: Sightek Nigeria Limited  
**Target Hardware**: ESP32-WROOM-32 (`4 MiB` Flash, `0 B` PSRAM)

---

## 1. Hardware Memory Envelope (`0 B` PSRAM) Constraints
1. **Single Concurrent TLS 1.2 Socket (`TLS_MAX_CONCURRENT_SOCKETS = 1`)**:
   - Measured on physical `TV-035DEC` silicon: each active ESP-IDF mbedTLS TLS 1.2 server session consumes `~42–46 KiB` peak during ECDHE handshake and `~34–44 KiB` steady state. With `0 B` PSRAM, only **1 concurrent HTTPS session** is safe (with `lru_purge_enable = true` automatically evicting idle sockets). Browsers and mobile apps work cleanly via HTTP/1.1 keepalive or sequential requests, but high-concurrency LAN multi-client stress is unsupported.
2. **Mutually Exclusive Wi-Fi HTTPS vs. BLE (`OperatingProfile::FULL` Disabled)**:
   - Retaining BLE controller DRAM (`~28–34 KiB`) concurrently with active Wi-Fi + `esp_https_server` drops idle heap to `~22 KiB`, causing TLS `-0x7F00` OOM (`HW-DEF-05`). Therefore `esp32dev_prod_connected` uses selectable boot-mode profiles (`LOCAL_WEB` releases `ESP_BT_MODE_BTDM`; `MOBILE` retains BLE while keeping HTTP/HTTPS off).
3. **Production User & WebSocket Caps**:
   - Production builds bound local accounts to `AUTH_MAX_USERS = 2` (1 Admin + 1 optional Operator/Service), `AUTH_MAX_SESSIONS = 3`, and `WS_MAX_CLIENTS = 2` (`8` essential topics) to guarantee deterministic DRAM headroom.

## 2. Security & Provisioning Limitations (Honest Disclosure)
1. **Hardware Secure Boot V2 & Flash Encryption Disabled**:
   - `ESP32-D0WD-V3 rev 3.1` supports both in silicon, but prebuilt Arduino-ESP32 (`2.0.17` / ESP-IDF `v4.4.7`) ships with `CONFIG_SECURE_BOOT=n` and `CONFIG_SECURE_FLASH_ENC_ENABLED=n`. Zero eFuses have been written.
   - **Consequence**: An attacker with physical UART/SPI flash access can read unencrypted NVS (`tv_net`, `tv_tls`, PBKDF2 hashes) or flash unsigned binaries via USB. OTA authenticity is protected at the **application layer** (ECDSA P-256 + SHA-256), not yet by hardware Secure Boot. Commercial units requiring tamper resistance must migrate to a custom ESP-IDF bootloader with factory eFuse provisioning.
2. **Self-Signed Local HTTPS Certificates**:
   - Offline LAN/AP devices cannot obtain public CA-signed certificates; per-device ECDSA P-256 self-signed certificates require one-time certificate trust/fingerprint pinning in the browser or mobile app.
3. **Production OTA Signing Key Requirement**:
   - `esp32dev_prod_*` profiles intentionally exclude the development ECDSA public key (`include/ota_keys_dev.h`) and **fail closed** for OTA until an external offline-generated `include/ota_keys_prod.h` is provided at release build time.

## 3. Hardware & Physical Validation Gaps Blocking Immediate Commercial Shipment
1. **Unwired Sensors**: Float switch, multi-step resistive reed ladder, and HX710B pressure sensor were **not physically wired** during the Phase 18 bench session (only open-circuit float chatter detection was exercised). Physical calibration accuracy and hydraulic pump-cycle tests remain pending.
2. **No Physical Hardware Interlocks Verified**: Independent hardware overflow switch, dry-run flow/current switch, and AC mains relay isolation are **not installed/verified** on the current bench PCB. `GPIO25` remains software-locked OFF (`safetyLockedOff = true`).
3. **Pending Physical Runs**: Live signed OTA `app0 -> app1` + rollback on silicon, BLE `MOBILE` pairing on silicon, host `pio test -e native` execution (host `g++` unavailable on this Windows PC), and the **72-hour continuous reliability soak** remain to be executed before commercial release sign-off.
4. **Future Phase 19 Cloud (`ENABLE_FIREBASE=0`)**:
   - `esp32dev_prod_wifi` (`359.06 KiB` free in `app0`) has ample Flash and DRAM headroom for Phase 19 Firebase outbound TLS, whereas `esp32dev_prod_connected` (`ENABLE_BLE=1`) will remain Flash-tight if Firebase is added concurrently with BLE.
