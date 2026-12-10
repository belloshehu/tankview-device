# TankView 2.0 — Phase 18 Resource Utilization & Multicore Architecture Report

**Organization**: Sightek Nigeria Limited  
**Confirmed Silicon**: `ESP32-D0WD-V3 rev 3.1`, Dual-Core Xtensa LX6 @ `240 MHz`, `4,194,304 B` Flash, `0 B` PSRAM, `327,680 B` usable static DRAM.

---

## 1. Consolidated 5-Task Dual-Core FreeRTOS Layout (Phase 18)

| Task Name | Core | Priority | Period | Allocated Stack | Measured `HwmFree` (`TV-035DEC` `[PHYSICAL]`) | Measured `MaxUs` | Notes |
|---|---:|---:|---:|---:|---:|---:|---|
| `ControlSafety` | **1** | `4` | `25 ms` | `4,096 B` | **`1,716 B`** (`>= 512 B` PASS) | `2,421 µs` (`Missed=0`) | Exclusive real-time control core; hardware TWDT subscribed |
| `StoragePrediction` *(Consolidated)* | **0** | `2` | `250 ms` (`1 s` pred) | `3,584 B` | `1,640 B` (`Storage`) / `916 B` (`Prediction`) pre-merge | `~4.6 ms` | Merged `Prediction` into `Storage` (`-1` task, `-3,584 B` stack + TCB DRAM) |
| `DisplayUI` | **0** | `1` | `200 ms` | `3,584 B` | **`1,124 B`** (`>= 512 B` PASS) | `44,313 µs` | ST7567 128×64 I2C (`0x3F`, contrast `200U`), `MenuManager` |
| `Network` | **0** | `2` | `100 ms` | `6,144 B` | **`988 B`** (`>= 512 B` PASS) | `80,924 µs` | Wi-Fi STA/AP, CaptivePortal, mDNS, NTP, WebServer, BLE (`connected`), OTA |
| `AuthWorker` | **0** | `1` | `200 ms` | `4,096 B` | **`3,124 B`** (`>= 512 B` PASS) | `10,693 µs` | Isolated async PBKDF2-HMAC-SHA256 (`50,000` iter) |
| `httpd` / `httpd_ssl` (IDF) | **0** | `2` | Event | `6,144 B` / `7,168 B` | Framework-managed | — | `TLS_MAX_CONCURRENT_SOCKETS = 1` + LRU purge; transient per-request scratch |
| **Total App Task Stacks** | — | — | — | **`21,504 B` (`21.0 KiB`) + `httpd` (`7.0 KiB`) = `28.0 KiB`** | All `>= 916 B` | `Missed=0` | Down from `32.0 KiB` (`6` app tasks) in Phase 17 (**`-4.0 KiB`**) |

## 2. Static DRAM & Measured Runtime Heap (`[COMPILE-TIME]` & `[PHYSICAL HARDWARE]`)

| Profile / Workload | Static DRAM | Boot Free Heap | Steady-State Idle Heap | Active TLS 1.2 Heap | Min Heap Seen | Largest Free Block | Verification Class |
|---|---:|---:|---:|---:|---:|---:|---|
| Phase 17 `hwtest` (Pre-`HW-DEF-05`, HTTP) | `123,904 B` | `58,260 B` | `28,520 B` | N/A (`HTTP_ONLY`) | `24,932 B` | `24,564 B` (`14%` frag) | **`[PHYSICAL HARDWARE]`** |
| Phase 17 `hwtest` (Pre-`HW-DEF-05`, HTTPS) | `123,904 B` | `58,208 B` | `22,004 B` | **FAIL (`-0x7F00` OOM)** | `18,552 B` | `17,396 B` (`21%` frag) | **`[PHYSICAL HARDWARE]`** |
| **Phase 18 `hwtest` (Post-`HW-DEF-05`, Live HTTPS `443`)** | `124,104 B` | **`82,596 B`** | **`60,296 B`** (`59,992 B` post-close) | **`15,500 B` (7/7 PASS)** | **`7,188 B`** (`0` OOM) | **`59,380 B` idle / `14,324 B` TLS** | **`[PHYSICAL HARDWARE]`** |
| Phase 18 `esp32dev_prod_connected` (`LOCAL_WEB`) | **`110,968 B`** (`-12.9 KiB`) | `~99 KiB` `[EST]` | **`~76 KiB` `[EST]`** | `~31 KiB` `[EST]` | `~23 KiB` `[EST]` | `~72 KiB` `[EST]` | `[COMPILE-TIME]` + `[ESTIMATED FROM HW]` |
| Phase 18 `esp32dev_prod_wifi` (`ENABLE_BLE=0`) | **`96,252 B`** (`-27.6 KiB`) | `~114 KiB` `[EST]` | **`~91 KiB` `[EST]`** | `~46 KiB` `[EST]` | `~38 KiB` `[EST]` | `~86 KiB` `[EST]` | `[COMPILE-TIME]` + `[ESTIMATED FROM HW]` |

> [!NOTE]
> Live runtime heap projections for `esp32dev_prod_connected` and `esp32dev_prod_wifi` derive directly from the physically measured `hwtest` HTTPS baseline (`60,296 B` idle / `15,500 B` active TLS) plus the exact measured `.dram0` static savings (`+13.1 KiB` / `+27.8 KiB`) and `StoragePrediction` task consolidation (`+3.5 KiB`). Direct physical flashing of the production profiles remains pending user flash authorization.
