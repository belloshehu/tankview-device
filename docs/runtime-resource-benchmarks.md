# TankView 2.0 — Runtime Resource Benchmarks (Preliminary Hardware Testing)

**Organization**: Sightek Nigeria Limited  
**Confirmed Hardware**: `4,194,304 B` (`4 MiB`) Flash | `0 B` PSRAM | `327,680 B` (`320 KiB`) Usable Static DRAM | Diagnostic-Sketch Free Heap Reference: `333,804 B`

---

## 1. Phase 14 / Phase 16 Compile-Time Resource Baseline (`[COMPILE-TIME MEASURED]`)

| Resource | Approved Budget / Ceiling | Measured (`esp32dev`) | Remaining Headroom |
|---|---:|---:|---:|
| Application Flash (`app0` / `app1`) | `1,703,936 B` (`1,664 KiB`) | `1,587,840 B` (`93.19%`) / `hwtest`: `1,588,192 B` (`93.21%`) | `116,096 B` (`113.38 KiB`) / `115,744 B` (`113.03 KiB`) |
| Static DRAM (`.dram0.data + .bss`) | `327,680 B` (`320 KiB`) | `121,072 B` (`36.95%`) / `hwtest`: `121,080 B` (`36.95%`) | `206,608 B` (`201.77 KiB`) |
| App FreeRTOS Task Stacks (6 + HTTP) | `327,680 B` | `30,720 B` (`30.00 KiB`) | — |
| Estimated Pre-Radio Boot Free Heap | `>= 60 KiB` target | `~147,216 B` `[ESTIMATED]` | Pending physical measurement |
| `webui` LittleFS Assets (`0x360000`) | `147,456 B` (`144 KiB` cap / `192 KiB` part) | `95,233 B` assets / `100,027 B` total (`50.9%`) | `~94.3 KiB` |
| `datafs` LittleFS History (`0x390000`) | `393,216 B` (`384 KiB`, `75%` cap) | `229,376 B` usable history | `68 d` Float / `11 d` Reed / `5 d` HX710B |

---

## 2. Runtime Workload Benchmark Matrix (`[PHYSICAL HARDWARE]` — Pending Upload Authorization)

Capture `[BENCH]` lines from Serial (`esp32dev_hwtest`, emitted every `10 s`) after a `60 s` stabilization window for each workload scenario below, and compare against Phase 14/16 resource budgets:

| # | Workload Scenario | Target Profile | Phase 14/16 Est. Min Free Heap | Measured `FreeHeap` (B) | Measured `MinFreeHeap` (B) | Measured `LargestBlock` (B) | Measured `Frag %` | `MinStack` (B) | `Pressure` State | Pass Gate (`>= 32 KiB` free, `>= 16 KiB` block, `0` WDT) |
|---:|---|---|---:|---:|---:|---:|---:|---:|---|---|
| 1 | Standalone operation (Wi-Fi/BLE idle) | `STANDALONE` | `~120–145 KiB` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` |
| 2 | Wi-Fi enabled (STA connected, idle) | `LOCAL_WEB` | `~75–105 KiB` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` |
| 3 | BLE enabled (advertising, no client) | `MOBILE` | `~70–100 KiB` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` |
| 4 | Web dashboard connected (1 client + WS) | `LOCAL_WEB` | `~55–85 KiB` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` |
| 5 | BLE client connected (LESC + notifications) | `MOBILE` | `~55–85 KiB` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` |
| 6 | Simultaneous Wi-Fi + BLE (where supported) | `LOCAL_WEB`+BLE (Boot: Wi-Fi AP + BLE Adv) | `~35–60 KiB` | **`80,804 B`** (`78.91 KiB`) | **`80,804 B`** | **`77,812 B`** (`75.99 KiB`) | **`4%`** | **`140 B`** (`HW-DEF-02`!) | `NORMAL` | **HEAP PASS / STACK FAIL (`HW-DEF-01`, `HW-DEF-02`)** |
| 7 | Historical queries (paginated `/history/*` + CSV) | `LOCAL_WEB` | `~50–80 KiB` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` |
| 8 | Predictive learning (`PredictionTask` batch) | `LOCAL_WEB` | `~55–85 KiB` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` |
| 9 | Predictive maintenance processing (`tick` + API) | `LOCAL_WEB` | `~55–85 KiB` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` |
| 10 | Concurrent workloads (Web + WS + Hist + Maint) | `LOCAL_WEB` | `~40–65 KiB` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` | `PENDING` |

---

## 3. FreeRTOS Per-Task Stack High-Water Mark Budget (`[TASKS_3S]` vs. `app_config.h`)

| Task Name | Core | Priority | Allocated Stack | Minimum Safe `HwmFree` | Measured `HwmFree` (B) | Measured `MaxUs` |
|---|---:|---:|---:|---:|---:|---:|
| `ControlSafety` | `1` | `4` | `4,096 B` | `>= 512 B` | **`1,628–1,640 B`** | `3,681–4,130 µs` (`Missed=0`) |
| `Prediction` | `0` | `2` | `4,096 B` | `>= 512 B` | **`1,424–1,428 B`** | `4,740–5,175 µs` (`Missed=0`) |
| `Storage` | `0` | `2` | `4,096 B` | `>= 512 B` | **`2,940–3,032 B`** | `303–2,627 µs` (`Missed=0`) |
| `DisplayUI` | `0` | `1` | `4,096 B` | `>= 512 B` | **`1,888–1,892 B`** | `12,961–13,055 µs` (`Missed=0`) |
| `Network` | `0` | `2` | `4,096 B` | `>= 512 B` | **`140–156 B` (FAIL — `HW-DEF-02`)** | `14,761–30,827 µs` (`Missed=0`) |
| `AuthWorker` | `0` | `1` | `4,096 B` | `>= 512 B` | **`3,136–3,140 B`** | `10,267–10,304 µs` (`Missed=0`) |

---

## 4. Phase 17 Go / No-Go Criteria Based on Live Benchmarks
- **GO for Phase 17 (OTA + Security Hardening)**: `LOCAL_WEB` steady-state `MinFreeHeap >= 48 KiB` and `LargestBlock >= 24 KiB` (sufficient for transient TLS/OTA buffers with BLE/WS paused during OTA), zero WDT resets, and all 6 tasks `HwmFree >= 512 B`.
- **MITIGATION REQUIRED**: If concurrent Wi-Fi + BLE drops `MinFreeHeap < 32 KiB`, enforce mutually exclusive `LOCAL_WEB` vs `MOBILE` radio profiles and keep `OperatingProfile::FULL` disabled on `0 B` PSRAM hardware.
