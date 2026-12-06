# TankView 2.0 — Preliminary Manufacturing Provisioning Workflow

> [!CAUTION]
> Irreversible hardware security steps (Secure Boot V2 and Flash Encryption eFuses) are **STRICTLY DISABLED** on development devices and must only execute on dedicated factory production units after full Phase 18 & Phase 20 acceptance testing passes.

## 1. Factory Station Sequence
1. **Hardware Inspection**: Confirm TankView V2 PCB, `ESP32-D0WD-V3` (`4 MiB` Flash, `0 B` PSRAM), ST7567 128×64 I2C GLCD (`0x3F`), and relay safety jumper/test load (no live mains pump connected).
2. **Approved Release Selection**: Select signed release bundle from `releases/tankview-<ver>-prod-<buildId>/factory/` and verify `SHA256SUMS.txt`.
3. **Initial Factory Flash (`esptool.py`, explicit offsets)**:
   - `0x1000` `bootloader.bin`
   - `0x8000` `partitions.bin` (`partitions/tankview_4mb.csv`)
   - `0x20000` `firmware.bin` (`esp32dev_prod` built with external `include/ota_keys_prod.h`)
   - `0x360000` `webui.bin` (LittleFS dashboard image)
4. **Immutable Device Identity Provisioning (`tv_mfg`)**:
   - Assign unique manufacturing `serialNumber` (e.g., `TV2-SN-YYYYNNNN`), `hardwareRevision` (`V2`), and `manufacturingBatch` via `DeviceIdentityService::provisionManufacturingData()`. Never use MAC or serial as a password.
5. **Unique Per-Device Credential Provisioning**:
   - Generate and write unique per-device ECDSA P-256 TLS cert + private key into `tv_tls/{dev_cert,dev_key}` (never a shared/universal key!).
   - Verify unique per-device 10-char CSPRNG WPA2 AP secret generated in `tv_net/ap_sec`.
   - Leave local admin account uninitialized (`SETUP_REQUIRED`) so the end customer sets their own 15–64 char passphrase using the physical GLCD challenge.
6. **Hardware Verification Bench (Safe Test Equipment)**:
   - ST7567 GLCD contrast (`200U`, default regulator ratio) & readability
   - Float switch, resistive reed ladder, and HX710B pressure ADC/serial interfaces
   - `GPIO25` relay output using low-voltage isolated test indicator (confirm fail-safe OFF at boot/reset)
   - `SW1`/`SW2` buttons, status LEDs, and buzzer
   - Wi-Fi STA/AP + mDNS + NimBLE LESC advertising check
7. **Factory Record & Future eFuse Step**: Record serial, MAC, firmware version, TLS cert SHA-256 fingerprint, and pass/fail log. Detailed acceptance tests remain in Phases 18 & 20; Secure Boot V2 / Flash Encryption eFuse burning is reserved for ESP-IDF factory builds post-Phase 20.
