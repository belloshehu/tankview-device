# TankView 2.0 — Phase 18 Production Validation & Test Report

**Organization**: Sightek Nigeria Limited  
**Last Updated**: 2026-12-08  
**Branch**: `phase18-prod-opt` (`v2.0.0-p18`)

> [!IMPORTANT]
> **Strict Honesty Policy**: Every result below is explicitly labeled as `[COMPILE-TIME]`, `[HOST TEST]`, `[PHYSICAL HARDWARE]`, or `[PENDING PHYSICAL EXECUTION]`. No unwired sensor test, unrun 72-hour soak, or unexecuted physical OTA run is claimed as passed.

---

## 1. Automated Build, Test & Security Verification (`[COMPILE-TIME]` & `[HOST TEST]`)

| Verification Gate | Class | Result | Evidence |
|---|---|---|---|
| `pio run -e esp32dev_prod_wifi` | `[COMPILE-TIME]` | **PASS** | `1,336,256 B` `.bin` (`78.42%` of `app0`, `359.06 KiB` free), `96,252 B` static DRAM (`29.37%`), `0` BLE/demo/mock/extended-diag bytes |
| `pio run -e esp32dev_prod_connected` | `[COMPILE-TIME]` | **PASS** | `1,602,864 B` `.bin` (`94.07%` of `app0`, `98.70 KiB` free), `110,968 B` static DRAM (`33.86%`) |
| `pio run -e esp32dev` | `[COMPILE-TIME]` | **PASS** | `1,628,656 B` `.bin` (`95.58%`), `123,920 B` static DRAM (`37.82%`) — zero dev regression |
| `npm run lint` & `npm run test` (Vitest) | `[HOST TEST]` | **PASS** | `eslint` `0` errors; `14/14` test suites, `59/59` tests PASS |
| `node scripts/build_dashboard.mjs` (`PROD_LITE`) | `[HOST BUILD]` | **PASS** | `tsc --noEmit` clean, `91.01 KiB` staged (`47.4%` of `192 KiB` `webui`, `-14.8%`), `0` CDNs, `0` mock leaks, `mklittlefs` PASS |
| `node scripts/test_firmware_release.mjs` | `[HOST TEST]` | **PASS (`6/6`)** | Real ECDSA P-256 sign/verify, wrong key, downgrade, digest tamper, channel tamper rejection |
| `package_firmware_release.mjs --package` & `--verify` | `[HOST CRYPTO]` | **PASS** | Verified signed `prod-wifi` (`1,336,256 B`) and `prod-connected` (`1,602,864 B`) bundles |
| `py_compile scripts/hw_soak_logger.py` | `[HOST TEST]` | **PASS** | 72-hour unattended soak logger syntax verified |
| Secret & `.gitignore` static scan | `[STATIC AUDIT]` | **PASS** | `0` private keys in tracked directories; `.keys/` and `releases/` ignored |
| `pio test -e native` (Unity host exec) | `[HOST TEST]` | **PENDING GCC HOST** | Host `g++` absent on this Windows workstation; Phase 17/18 Unity suites syntax-checked with `xtensa-esp32-elf-g++ -Wall -Wextra` |

## 2. Completed Physical Silicon Bench Tests (`TV-035DEC`, `COM3`, `ESP32-D0WD-V3 rev 3.1`)

| Test Area | Result (`[PHYSICAL HARDWARE]`) | Measured Evidence |
|---|---|---|
| Cold Boot & Chip ID | **PASS** | `ESP32-D0WD-V3 Rev=3`, `240 MHz`, `2` cores, `4,194,304 B` Flash, `0 B` PSRAM, `ResetReason=POWER_ON`, `RelayLockedOff=YES`, `RelayEnergized=NO` |
| `HW-DEF-01`..`05` Defect Resolution | **ALL 5 FIXED & VERIFIED** | `0` TWDT resets, `Network HwmFree=988–1,136 B`, `AppPart=1,703,936 B`, **`0` `bootloader_mmap` errors**, live HTTPS TLS 1.2 OOM fixed (`60,296 B` idle heap) |
| Wi-Fi STA & External 4G MiFi (`MTN_4G_854DDB`) | **PASS** | Connected in `2 s` (`ch=11`, `rssi=-46..-64 dBm`, DHCP `192.168.0.2`/`192.168.0.5`), automatic reconnect backoff verified during router drop |
| Live HTTPS TLS 1.2 (`443`), HSTS, Identity & Security | **PASS** | Provisioned `sn=TV2-SN-20260001` (`tv_mfg`) & unique per-device ECDSA P-256 cert (`tv_tls`, `fp=2c6b95419144b072`). 7/7 live TLS 1.2 requests passed (`GET /` `200`, `/api/v1/device` `200`, `/api/v1/auth/status` `200` with `TLS_ACTIVE` & `nvsEncryptionActive=false`, `/api/v1/firmware/status` & `/api/v1/security/status` `401`, HSTS `max-age=31536000`). Active TLS heap `15,500 B`, `MinHeap=7,188 B`, post-close `59,992 B` (`0` leaks). Origin spoofing (`tankview-035dec.evil.com`, `evil.local.attacker.com`, `192.168.evil.com`) returned `403 origin_rejected` |
| WebSocket `/ws/v1` | **PASS** | `HTTP 101 Switching Protocols` + live `{"action":"ping"}` → `{"type":"heartbeat","data":{"pong":true}}` |
| ST7567 GLCD Contrast (`200U`) | **PASS** | Visually confirmed ON, crisp, and readable by operator on physical TankView V2 PCB |
| Open-Circuit Float Sensor Fault Detection | **PASS** | Unwired `GPIO36` float input correctly detected `UNSTABLE` → `FAULTY / CHATTERING`, set `sensorless=YES`, kept `pump=OFF` |

## 3. Pending Physical Hardware Validation (Blocking Commercial Sign-Off)

| Pending Test | Reason Not Yet Completed | Next Action |
|---|---|---|
| Live `esp32dev_prod_wifi` & `esp32dev_prod_connected` on-chip flash & heap measurement | No flashing without explicit per-upload authorization (`AGENTS.md` Rule 25) | Flash approved RC to `COM3` (`0x20000` + `0x360000`) and record `[BENCH]` |
| Interactive `SW1`/`SW2` GLCD `Physical Auth` → Initial Admin Setup + PBKDF2 timing | Requires operator button press to read 6-char GLCD challenge | Execute 2-minute interactive bench step |
| Live Signed Dual-Slot OTA (`app0 -> app1`) + `BootValidationManager` + Rollback (`app1 -> app0`) | Follows Initial Admin Setup & GLCD `Auth OTA upd` challenge | Stream verified signed `.bin` over `https://<ip>:443` |
| Physical BLE `MOBILE` profile LESC pairing & telemetry (`esp32dev_prod_connected`) | Requires switching to `MOBILE` profile + smartphone BLE client | Run with `mobile-ble-reference` / nRF Connect |
| Wired Float Switch, Resistive Reed Ladder, HX710B Pressure Sensor & Low-V Relay Switching | Sensors & test relay load not physically wired on bench PCB during session | Wire sensors on test rig and run `HW-03..HW-14` |
| **72-Hour Continuous Reliability & Stress Soak** | Requires 72 continuous wall-clock hours | Run `scripts/hw_soak_logger.py --port COM3 --duration-hours 72` |

---

## 4. Phase 18.1 Domestic UX & Single-Admin Verification (`2026-12-09`)

| Verification Gate | Class | Result | Evidence |
|---|---|---|---|
| `pio run -e esp32dev_prod_wifi` | `[COMPILE-TIME]` | **PASS** | `1,340,665 B` Flash (`78.68%` of `app0`, `-1,751 B` vs pre-18.1), `96,748 B` static DRAM (`29.53%`) |
| `pio run -e esp32dev_prod_connected` | `[COMPILE-TIME]` | **PASS** | `1,607,421 B` Flash (`94.34%` of `app0`, `-1,411 B`), `111,464 B` static DRAM (`34.02%`, `-144 B`) |
| `pio run -e esp32dev` | `[COMPILE-TIME]` | **PASS** | `1,637,949 B` Flash (`96.13%`), `123,944 B` static DRAM (`37.82%`) |
| `npm run typecheck` & `npm run lint` | `[HOST TEST]` | **PASS** | `tsc --noEmit` `0` errors; `eslint src tests` `0` errors |
| `npm run test` (Vitest) | `[HOST TEST]` | **PASS** | **`15/15` suites, `64/64` tests PASS** (incl. new `domestic-ux-phase18-1.test.tsx`: public Home float honesty, mandatory factory password-change gate, 3-tab nav, 3 pump modes, 7 Settings groups, Display settings, 6-step Wizard) |
| `node scripts/build_dashboard.mjs` (`PROD_LITE`) | `[HOST BUILD]` | **PASS** | `94.31 KiB` staged (`49.1%` of `192 KiB` `webui`), `0` CDNs, `0` mock leaks, all `/www/...` paths `<= 31` chars |
| `node scripts/test_firmware_release.mjs` | `[HOST TEST]` | **PASS (`6/6`)** | ECDSA P-256 sign/verify, wrong key, downgrade, tamper rejection |
| Mock Preview Visual Screenshot Check | `[SIMULATED / MOCK PREVIEW]` | **PASS** | Captured `p18_1_home_desktop.png`, `p18_1_home_mobile.png`, `p18_1_admin_login.png` via headless Chrome against local Vite mock preview |
| Physical Hardware Flashing (`COM3`) of Phase 18.1 Build | `[PENDING PHYSICAL EXECUTION]` | **AWAITING APPROVAL** | Not flashed per `AGENTS.md` Rule 25 & Phase 18.1 Section 14 |
