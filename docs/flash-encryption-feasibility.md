# TankView 2.0 — ESP32 Flash Encryption & NVS Encryption Feasibility

## 1. Verified Hardware & Framework Baseline
- **Silicon**: `ESP32-D0WD-V3 (revision v3.1)` supports hardware AES-256 Flash Encryption (XTS/ECB transparent flash cache decryption) and NVS Encryption (AES-XTS via `nvs_keys` partition).
- **Active Framework**: Prebuilt Arduino-ESP32 `2.0.17` (`ESP-IDF v4.4.7`) ships with `CONFIG_SECURE_FLASH_ENC_ENABLED` and `CONFIG_NVS_ENCRYPTION` **disabled**.

## 2. Technical Evaluation

| Aspect | Assessment |
|---|---|
| **Development vs. Release Mode** | *Development mode* allows UART re-flashing (`FLASH_CRYPT_CNT` odd count, up to 3 re-flashes); *Release mode* permanently disables UART download / JTAG (`DISABLE_DL_ENCRYPT`, `DISABLE_DL_DECRYPT`, `FLASH_CRYPT_CNT=0x7F`), allowing updates strictly via signed OTA. |
| **Key Provisioning** | Per-device hardware-generated random 256-bit key in eFuse `BLK1` (recommended so one compromised device cannot decrypt another unit's flash), or factory-injected key stored strictly in HSM (never in source control). |
| **NVS Encryption Compatibility** | Requires an additional `4 KiB` encrypted `nvs_keys` partition in the partition table and `nvs_flash_secure_init()`. Protects `tv_auth`, `tv_net`, `tv_tls`, and `nimble_bond` against physical SPI flash readout. |
| **OTA Compatibility** | Fully compatible with dual-slot OTA: `esp_ota_write()` transparently encrypts plaintext OTA image bytes into the inactive flash slot using the chip's unique `BLK1` key. |
| **Recovery Implications** | Once enabled in Release mode, USB serial re-flashing is permanently disabled unless UART download mode is left open (which weakens physical readout protection). Failed updates MUST rely on dual-slot bootloader rollback and restricted Recovery Mode. |

## 3. Phase 17 Status & Strategy
- **Current Status**: **DISABLED (`flashEncryptionEnabled: false`, `nvsEncryptionEnabled: false`) — ZERO eFuses burned.**
- **Production Strategy**: Enable Release-mode per-device Flash Encryption + `nvs_keys` NVS Encryption only during commercial factory provisioning (ESP-IDF custom bootloader build) after Phase 18/20 validation completes. Never commit production encryption keys to Git.
