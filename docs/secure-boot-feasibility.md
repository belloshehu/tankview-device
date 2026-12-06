# TankView 2.0 — ESP32 Secure Boot Feasibility Assessment

## 1. Verified Hardware & Framework Baseline
- **Confirmed Silicon**: `ESP32-D0WD-V3 (revision v3.1)` (ECO3), `4 MiB` Flash, `0 B` PSRAM.
- **Active Framework**: Arduino-ESP32 `2.0.17` (`framework-arduinoespressif32 @ 3.20017.0`, precompiled `ESP-IDF v4.4.7`).

## 2. Feasibility Analysis

| Aspect | Assessment |
|---|---|
| **Hardware Support** | **Supported (Secure Boot V2 — RSA-PSS 3072)**. ESP32 ECO3 (`rev >= v3.0`) natively supports Secure Boot V2 in ROM, replacing deprecated V1. |
| **Framework Support** | **NOT enabled in prebuilt `framework = arduino` binaries.** Arduino-ESP32 ships a precompiled bootloader (`bootloader_dio_40m.bin`) with `CONFIG_SECURE_BOOT` disabled. Enabling real Secure Boot V2 requires building a custom bootloader via ESP-IDF (`framework = espidf` or Arduino as an ESP-IDF component). |
| **Flash Layout Impact** | Secure Boot V2 bootloader grows past `0x8000` (requires `~32–44 KiB`), pushing the partition table from `0x8000` to `0x10000` (`+32 KiB` shift). That requires re-aligning `nvs`, `otadata`, and trimming `~32 KiB` from `datafs` or `app0`/`app1` on 4 MiB flash. |
| **Signing & OTA Compatibility** | Bootloader verifies RSA-3072 signature block appended to `app0`/`app1` images on every boot; compatible with dual-slot OTA (`esp_ota_ops`) when OTA packages are signed with the same RSA-3072 key. |
| **Recovery Implications** | Any unsigned or mismatched-key firmware flashed over USB or OTA fails ROM/bootloader verification and will not boot. Only images signed by the burned key digest can ever boot on that chip. |
| **Irreversible Consequences** | Burning `ABS_DONE_0` and `BLK2` public-key digest eFuses is **permanent and irreversible**. Losing the production RSA-3072 private key permanently bricks field OTA capability for all provisioned units. |

## 3. Phase 17 Policy & Manufacturing Plan
- **Current Development Device Status**: **DISABLED — ZERO eFuses burned.**
- **Active Phase 17 Protection**: Application-level **ECDSA P-256 + SHA-256** verification (`FirmwareSignatureVerifier`) authenticates every OTA manifest and binary before committing the inactive slot. This is explicitly reported as separate from hardware Secure Boot (`secureBootEnabled: false`).
- **Commercial Manufacturing Path (Post-Phase 20)**: Migrate release bootloader build to ESP-IDF `arduino` component, generate HSM-backed RSA-3072 Secure Boot V2 keys, burn key digest at factory test jig only after passing full hardware acceptance tests, and retain signed recovery firmware in secure release storage.
