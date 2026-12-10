# TankView 2.0 — Production Build Profiles (`platformio.ini`, Phase 18)

**Organization**: Sightek Nigeria Limited  
**Shared Verified Hardware Baseline**: `board = esp32dev`, `framework = arduino`, `partitions/tankview_4mb.csv`, `littlefs`, `olikraus/U8g2 @ 2.36.18`, TankView V2 GPIOs, ST7567 contrast `200U`.

---

## 1. PlatformIO Environment Matrix

| Environment | Channel | External Deps | Compile-Time Feature Flags | Purpose | Measured `.bin` / Static DRAM |
|---|---|---|---|---|---|
| **`esp32dev`** | `dev` | `U8g2`, `NimBLE-Arduino` | All features enabled (`LOG_LEVEL=4`, `DEV_SIMULATION=1`, `EXTENDED_DIAGNOSTICS=1`, `ANALYTICS=1`, `EXPORT=1`, `BLE=1`, `OTA=1`) | Daily development, simulations, debug & full dashboard testing | `1,628,656 B` (`95.58%`) / `123,920 B` (`37.82%`) |
| **`esp32dev_hwtest`** | `hwtest` | `U8g2`, `NimBLE-Arduino` | `esp32dev` + `-DTANKVIEW_HWTEST_DIAG=1` (`[BENCH]`, `[TASKS_3S]`, USB-serial factory bench provisioning) | Physical hardware validation & 72-hour soak logging | `1,630,064 B` (`95.66%`) / `124,104 B` (`37.87%`) |
| **`esp32dev_staging`** | `staging` | `U8g2`, `NimBLE-Arduino` | `STAGING_BUILD=1`, `LOG_LEVEL=3`, `CORE_DEBUG_LEVEL=2`, `BLE=1`, `OTA=1` | Pre-release QA soak | Shares `common_esp32_ble` |
| **`esp32dev_prod_wifi`** | `prod-wifi` | **`U8g2` ONLY** (`1` dep!) | `-Os`, `-ffunction-sections`, `-fdata-sections`, `-Wl,--gc-sections`, `PROD_BUILD=1`, `LOG_LEVEL=2`, `CORE_DEBUG_LEVEL=1`, `BLE=0`, `OTA=1`, `ANALYTICS=0`, `EXPORT=0`, `EXTENDED_DIAGNOSTICS=0`, `DEV_SIMULATION=0` (`lib_ignore = NimBLE-Arduino, Ble, Simulation`) | **Primary lightweight Wi-Fi commercial RC** (largest Flash/RAM/OTA/Phase 19 headroom) | **`1,336,256 B` (`78.42%`, `359.06 KiB` free)** / **`96,252 B` (`29.37%`)** |
| **`esp32dev_prod_connected`** *(and `esp32dev_prod` alias)* | `prod-connected` / `prod` | `U8g2`, `NimBLE-Arduino` (`2` deps) | Same production optimizations with `BLE=1` (Peripheral-only, Core 0 pinned, logs disabled, mutually exclusive `LOCAL_WEB` vs `MOBILE` boot-mode radio profile) | **Connected commercial RC** (Wi-Fi + field BLE commissioning) | **`1,602,864 B` (`94.07%`, `98.70 KiB` free)** / **`110,968 B` (`33.86%`)** |
| **`native`** | host | Unity | `-std=gnu++11 -Wall -Wextra -DTANKVIEW_NATIVE_TEST` | Host unit & security tests | Host binary |

## 2. Reproducible Build Commands

```bash
# Build Production Wi-Fi RC
pio run -e esp32dev_prod_wifi

# Build Production Connected (Wi-Fi + BLE) RC
pio run -e esp32dev_prod_connected

# Build Development Profile
pio run -e esp32dev

# Build Lightweight Embedded Dashboard (PROD_LITE -> data/www/)
node scripts/build_dashboard.mjs

# Package & Sign Production Release Bundle (offline private key)
node scripts/package_firmware_release.mjs --package --env esp32dev_prod_wifi --channel prod-wifi --key <offline-key.pem> --out releases/rc-wifi
node scripts/package_firmware_release.mjs --verify releases/rc-wifi --pubkey <pub-key.pem>
```
