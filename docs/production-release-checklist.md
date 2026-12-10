# TankView 2.0 — Production Release Readiness Checklist (Phase 18)

**Organization**: Sightek Nigeria Limited  
**Release Candidate**: `v2.0.0-p18` (branch `phase18-prod-opt`)  
**Commercial Readiness Gate**: **NOT YET COMMERCIALLY RELEASED** — pending physical completion of unwired sensor tests, live signed OTA end-to-end run, and 72-hour continuous hardware soak.

---

## 1. Compile-Time, Security & Automated Gates
- [x] `esp32dev_prod_wifi` compiles cleanly and fits well within `1,664 KiB` `app0` (`78.42%` / `359.06 KiB` free) and `320 KiB` DRAM (`29.4%`).
- [x] `esp32dev_prod_connected` compiles cleanly and fits within `1,664 KiB` `app0` with improved headroom after Phase 18 stripping.
- [x] `esp32dev` (development) and `esp32dev_hwtest` (hardware test) remain intact with zero regression.
- [x] `partitions/tankview_4mb.csv`, board target (`esp32dev`), TankView V2 GPIOs, and ST7567 GLCD contrast (`200U`) preserved untouched.
- [x] Zero private keys, plaintext passwords, mock credentials, or external CDNs in repository, firmware binaries, or `data/www/`.
- [x] `PROD_LITE` embedded dashboard passes `tsc --noEmit`, `eslint` (`0` errors), Vitest (`14/14` suites, `59/59` tests), offline/mock audit, `<= 31`-char LittleFS paths, and `mklittlefs` packing (`91.01 KiB` = `47.4%` of `192 KiB`).
- [x] ECDSA P-256 release packaging & verification passes (`6/6` automated tests + signed `prod-wifi` and `prod-connected` release bundles).
- [x] `GPIO25` relay fail-safe OFF lock verified at compile time and on physical cold boot (`RelayLockedOff=YES`, `RelayEnergized=NO`).

## 2. Physical Silicon Validation Gates (`TV-035DEC`, `COM3`)
- [x] Cold boot, `ESP32-D0WD-V3 rev 3.1`, `4 MiB` Flash, `0 B` PSRAM confirmed on silicon.
- [x] `HW-DEF-01` (TWDT), `HW-DEF-02` (`Network` stack), `HW-DEF-03` (`AppPart` metadata), `HW-DEF-04` (`bootloader_mmap` multicore race), and `HW-DEF-05` (HTTPS TLS 1.2 OOM) physically resolved and verified.
- [x] Live HTTPS TLS 1.2 (`443`) + HSTS + per-device ECDSA P-256 cert (`tv_tls`) + immutable `tv_mfg` serial + fail-closed `401`/`503` + Origin spoofing `403` verified on silicon (`60.3 KiB` idle heap, `15.5 KiB` active TLS, `0` leaks).
- [x] ST7567 GLCD visual contrast (`200U`) crisp and readable; open-circuit float-switch fault detection verified (`FAULTY / CHATTERING`, `pump=OFF`).
- [ ] **PENDING**: Physical `SW1`/`SW2` interactive GLCD menu & `Physical Auth` end-to-end login + PBKDF2 timing measurement on silicon.
- [ ] **PENDING**: Physical live signed dual-slot OTA (`app0 -> app1`), `BootValidationManager` confirmation, and automatic/authorized rollback (`app1 -> app0`) on silicon.
- [ ] **PENDING**: Physical bench validation of wired **Float Switch**, **Resistive Reed Ladder**, **HX710B Pressure Sensor**, and **safe low-voltage relay switching / max-runtime lockout**.
- [ ] **PENDING**: Physical BLE LESC pairing & telemetry test in `MOBILE` profile (`esp32dev_prod_connected`).
- [ ] **PENDING**: **72-hour continuous hardware reliability & stress soak** (`scripts/hw_soak_logger.py` — `0` unexpected resets, `0` WDT events, `0` alloc failures, flat heap trend).
- [ ] **PENDING (Commercial Hardening Gate)**: Provision production ECDSA P-256 OTA key (`include/ota_keys_prod.h`), decide on custom ESP-IDF Secure Boot V2 / Flash Encryption for physical flash readout protection, and perform electrical safety certification before energizing any AC mains pump load.
