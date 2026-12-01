# TankView 2.0 — Frontend Resource Budget & ESP32 Core Isolation

---

## 1. Verified Phase 11 Production Asset Budget

Measured directly from `node scripts/build_dashboard.mjs` (level-9 gzip staged into `data/www/`):

| Staged Asset (`data/www/...`) | Uncompressed | Gzipped (Staged) | Share of `webui` (`448 KiB`) |
|---|---:|---:|---:|
| `/www/assets/index-BMk4zeV7.js.gz` | `128.69 KiB` | `36.65 KiB` | `8.18%` |
| `/www/assets/index-CT9ZCt2u.css.gz` | `23.87 KiB` | `5.42 KiB` | `1.21%` |
| `/www/theme-init.js.gz` | `0.56 KiB` | `0.37 KiB` | `0.08%` |
| `/www/index.html.gz` | `0.51 KiB` | `0.32 KiB` | `0.07%` |
| `/www/asset-manifest.json` | `1.29 KiB` | `1.29 KiB` | `0.29%` |
| **Total Staged** | **`153.63 KiB`** | **`44.05 KiB`** | **`9.83%`** |

- **Partition Capacity (`webui`)**: `448.00 KiB` (`458,752 B`)
- **Hard Staged Budget (`scripts/build_dashboard.mjs`)**: `320.00 KiB` (`327,680 B`) — leaving `128 KiB` for LittleFS block metadata & wear leveling.
- **Phase 11 Target**: `<= 150.00 KiB` — **achieved `44.05 KiB`** (`~275.95 KiB` remaining within the hard budget for Phase 12 animated tank visualizations and Phase 13 Chart.js analytics!).

---

## 2. ESP32 Core Isolation During Web Dashboard Activity

```mermaid
flowchart LR
    subgraph Core0["ESP32 Core 0 (Network & Storage Workload)"]
        HTTP["Esp32HttpServerTransport\n1 KiB chunked static gzip streaming\nStrict CSP on HTML"]
        API["ApiRouter & AuthenticationManager\nPBKDF2 / Session / CSRF / RBAC"]
        WS["WebSocketManager\nMax 4 clients, single socket/tab"]
        LFS["LittleFS webui (read-only serve)\n+ datafs (async storage)"]
    end

    subgraph IPC["Lock-Free / Bounded IPC"]
        Snap["TelemetrySnapshot\n(Atomic Read Copy)"]
        CmdQ["CommandGateway\nBounded Queue"]
    end

    subgraph Core1["ESP32 Core 1 (Hard Real-Time Control — High Priority, TWDT)"]
        Safe["SafetyManager\nIndependent Interlocks"]
        Sens["SensorManager\nDeterministic Sampling"]
        Pump["PumpController\nDeterministic FSM"]
        Pred["PredictionEngine\nAdvisory Statistics"]
    end

    HTTP --> LFS
    HTTP --> API --> CmdQ --> Core1
    Core1 --> Snap --> WS
    Core1 --> Snap --> API
```

- **Zero Core 1 Interference**: Serving static gzipped dashboard files (`1 KiB` chunks on Core 0) and maintaining a single WebSocket per tab never acquires blocking locks held by Core 1 safety, sensor, or pump loops.
- **Zero Static DRAM Overhead**: Adding the strict `Content-Security-Policy` header in `Esp32HttpServerTransport.cpp` places only read-only string literals in flash `.rodata` (`0 B` added to `.dram0.bss`).
