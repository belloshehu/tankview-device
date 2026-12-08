# TankView 2.0 — Production Manufacturing & Provisioning Guide (Phase 18)

**Organization**: Sightek Nigeria Limited  
**Hardware**: TankView V2 PCB + ESP32-WROOM-32 (`ESP32-D0WD-V3 rev 3.1`, `4 MiB` Flash, `0 B` PSRAM)

> [!CAUTION]
> **Zero Irreversible eFuse Writes in Current Arduino-ESP32 Flow**: Secure Boot V2 and AES-256 Flash Encryption eFuses remain **DISABLED** and MUST NOT be burned until migrating to a dedicated custom ESP-IDF production bootloader and completing full 72-hour acceptance QA.

---

## 1. Approved Production Flash Layout (`partitions/tankview_4mb.csv` — Unchanged)

| Region | Offset | Artifact | Size / Limit |
|---|---:|---|---:|
| Bootloader | `0x1000` | `bootloader.bin` | `~17.5 KiB` |
| Partition Table | `0x8000` | `partitions.bin` | `3 KiB` |
| NVS | `0x9000` | *(Preserved — never overwritten in field)* | `32 KiB` |
| OTA Data | `0x11000` | `boot_app0.bin` | `8 KiB` |
| `app0` | `0x20000` | `firmware.bin` (`esp32dev_prod_wifi` or `esp32dev_prod_connected`) | `1,664 KiB` (`1,703,936 B`) |
| `app1` | `0x1C0000` | Inactive dual-slot OTA target | `1,664 KiB` (`1,703,936 B`) |
| `webui` | `0x360000` | `webui.bin` (`PROD_LITE` LittleFS, `91.01 KiB` staged) | `192 KiB` (`196,608 B`) |
| `datafs` | `0x390000` | *(Never auto-formatted; initialized once in factory if blank)* | `384 KiB` (`393,216 B`) |
| `coredump` | `0x3F0000` | Crash forensics | `64 KiB` |

## 2. Factory Release Packaging & Verification
1. Place the offline-stored production ECDSA P-256 **public** key in gitignored `include/ota_keys_prod.h` (private signing key remains on an offline HSM/air-gapped host; never committed to Git).
2. Build the approved profile (`pio run -e esp32dev_prod_wifi` or `pio run -e esp32dev_prod_connected`) and pack `PROD_LITE` `webui.bin` (`node scripts/build_dashboard.mjs` + `mklittlefs`).
3. Package and cryptographically sign the release bundle:
   ```bash
   node scripts/package_firmware_release.mjs --package --env esp32dev_prod_wifi --channel prod-wifi --build-id <YYYYMMDDHHMM> --key <offline-prod-priv.pem> --out releases/tankview-2.0.0-prod-wifi
   node scripts/package_firmware_release.mjs --verify releases/tankview-2.0.0-prod-wifi --pubkey <prod-pub.pem>
   ```
4. Flash factory binaries via `esptool.py` using explicit offsets (`0x1000`, `0x8000`, `0x11000`, `0x20000`, `0x360000`) — never rely on PlatformIO's default upload offsets (`0xe000`/`0x10000`).

## 3. Per-Unit Identity & TLS Provisioning (Verified on `TV-035DEC`)
1. Generate a **unique per-device** ECDSA P-256 X.509 certificate (`~721 B`) and private key (`~227 B`) for `CN=tankview-<id>.local` (SAN: `DNS:tankview-<id>.local,IP:192.168.4.1`). Never share a universal private key across units!
2. Provision immutable manufacturing identity (`tv_mfg`: `serialNumber`, `hardwareRevision="V2"`, `batchId`) and `tv_tls` (`dev_cert`, `dev_key`) at the factory bench station (verified live on `TV-035DEC`: `sn=TV2-SN-20260001`, `TLS_ACTIVE`, `fp=2c6b95419144b072`).
3. Verify unique 10-char CSPRNG WPA2 AP passphrase exists in `tv_net/ap_sec` and local admin credentials remain uninitialized (`SETUP_REQUIRED`) so the customer sets their own 15–64 char passphrase via physical GLCD challenge.

## 4. Field Servicing & USB Recovery
- **Primary Update Path**: Signed dual-slot OTA over HTTPS (`app0` ↔ `app1`) with ECDSA P-256 verification, offline `BootValidationManager`, and automatic bootloader rollback.
- **Controlled USB Servicing Fallback**: If a unit enters `RECOVERY_REQUIRED` or requires `webui` resynchronization, authorized technicians flash verified `factory/` artifacts to `0x20000` and/or `0x360000` via `esptool.py` **without touching `0x9000` (`nvs`) or `0x390000` (`datafs`)**.
