# AGENTS.md — TankView 2.0 Engineering Guidelines

This file is the authoritative engineering contract for **TankView 2.0** (Sightek Nigeria Limited).
**Every agent and engineer MUST read this file and [docs/progress.md](docs/progress.md) before starting any implementation phase.**

---

## 1. Project Identity & Mission

- **Product**: TankView 2.0 — Intelligent, predictive, self-learning, and fault-tolerant water management controller.
- **Organization**: Sightek Nigeria Limited.
- **Core Mandate**: Operate safely, deterministically, and completely **offline** (independent of internet connectivity), providing local Wi-Fi web control, universal water-level sensing, explainable statistical intelligence, and defense-in-depth hardware/software pump safety.

---

## 2. Baseline Platform & Toolchain (Verified Phase 1)

Do **not** change the board, framework, partition table, or build system without explicit user approval.

| Parameter | Baseline Value |
|---|---|
| Workspace Root | `/Users/belloshehu/Documents/PlatformIO/Projects/tankview device v2` |
| Build System | PlatformIO Core `6.2.0` (CLI: `~/.platformio/penv/bin/pio`) |
| Platform | `espressif32` `6.8.1` |
| Target Board | `esp32dev` (Espressif ESP32 Dev Module — Dual-Core Xtensa LX6 @ 240 MHz) |
| Framework | `arduino` (`framework-arduinoespressif32` `3.20017.0` / Arduino-ESP32 `2.0.17`, ESP-IDF `v4.4.7-dirty`) |
| Compiler | `xtensa-esp32-elf-gcc/g++` `8.4.0+2021r2-patch5` (`gnu99` / `gnu++11`) |
| Memory / Flash | **Confirmed Physical Hardware (Phase 14)**: Physical Flash = **`4,194,304 B` (`4 MiB`)**, PSRAM = **`0 B`** (Free PSRAM = `0 B`), Diagnostic-sketch free heap = `333,804 B` (~`326 KiB`, NOT full-firmware runtime heap), Usable static DRAM = `327,680 B` (`320 KiB`) |
| Partition Table | Approved `partitions/tankview_4mb.csv` (`DEC-P15-01 Option A`: `app0`: `1,664 KiB`, `app1`: `1,664 KiB`, `webui`: `192 KiB`, `datafs`: `384 KiB`, `nvs`: `32 KiB`, `otadata`: `8 KiB`, `coredump`: `64 KiB`) — **do NOT modify without approval** |
| Filesystem Config | `board_build.filesystem = littlefs` (isolated `webui` & `datafs`; staged `/www/...` paths MUST stay `<= 31` chars) |
| Dashboard Host Tooling | Node.js `v25.6.0`, npm `11.8.0` |

> **Mandatory Confirmed Hardware Constraints (Phase 14+)**:
> - **4 MiB Flash Ceiling (`4,194,304 B`)**: Application firmware MUST fit inside the approved `1,664 KiB` (`1,703,936 B`) `app0` slot (`DEC-P15-01 Option A`, not the full 4 MiB flash). Never assume extra flash or modify `partitions/tankview_4mb.csv` without explicit approval.
> - **Zero PSRAM (`0 B`)**: Never assume PSRAM is available and never add PSRAM-dependent libraries. Design every module, buffer, TLS socket limit, and future BLE/Firebase feature for internal SRAM only.
> - **Fabricated PCB & GPIO Preservation**: Preserve the existing TankView V2 PCB, ESP32 board (`esp32dev`), and verified GPIO assignments in `include/board_config.h`. Do not migrate hardware without measurable technical evidence and explicit user approval.
> - **Workspace Path Warning**: The project path contains spaces (`tankview device v2`). Always double-quote filesystem paths in shell commands, build scripts, and PlatformIO extra scripts.

---

## 3. Non-Negotiable Engineering & Safety Rules

### 3.1 Project & Platform Integrity
1. **Single PlatformIO root**: Never create another PlatformIO project or nested firmware project inside this repository.
2. **Protect `platformio.ini`**: Never overwrite or alter board, framework, partition scheme, or filesystem settings in `platformio.ini` without explicit justification and user approval.
3. **Preserve working code**: Keep existing functionality working and keep the firmware compilable (`pio run`) at the end of every phase.
4. **Minimal dependencies**: Prefer built-in ESP-IDF / Arduino-ESP32 components (`mbedtls`, `nvs_flash`, `Preferences`, `LittleFS`, `esp_http_server`/`esp_https_server`, `freertos`, `driver/pcnt`, `esp_task_wdt`) over third-party libraries unless a clear capability gap exists. Pin exact versions for every added dependency.

### 3.2 Safety-First Pump Control
5. **Fail-safe default OFF**: Pump relay outputs MUST default to `OFF` (de-energized) during power-on, reset, brownout, watchdog timeout, unhandled fault, and invalid configuration states.
6. **Single control authority**: All pump commands (automatic logic, web API, WebSocket, physical buttons, future BLE, future Firebase/cloud) MUST route through `PumpController` and be vetted by `SafetyManager`.
7. **No safety bypass**: Manual control, test hooks, predictive fallback, and remote commands MUST NEVER bypass critical safety interlocks (independent overflow, dry-run, electrical fault, max runtime, emergency stop).
8. **Never bypass safety to pass tests**: If a test conflicts with a safety invariant, fix the test or the bug—never weaken the safety interlock.
9. **Prediction is advisory, never an interlock override**: Historical fill durations or virtual level estimates must NEVER authorize unsafe pumping. Independent safety interlocks remain active at all times.
10. **Measured vs. Estimated distinction**: Predicted/virtual water levels MUST carry explicit metadata distinguishing them from direct sensor measurements across firmware state, API payloads, WebSocket frames, and UI rendering.

### 3.3 Real-Time Architecture & Resource Discipline
11. **Core isolation**: Keep time-critical sensing, safety supervision, and pump state machine execution on **Core 1** (high priority, hardware Task Watchdog subscribed), isolated from Wi-Fi, HTTPS/TLS, WebSocket, authentication, and BLE workloads on **Core 0**.
12. **No blocking in control paths**: Never perform network I/O, TLS handshakes, PBKDF2 hashing, or synchronous flash writes inside safety, sensor-critical, or pump-control loops.
13. **Bounded memory & storage**: Use fixed-size structs, static allocation, and bounded ring buffers/queues. Avoid dynamic heap churn and unbounded `Arduino String` concatenation in long-running tasks. Respect the `320 KB` DRAM (no PSRAM) budget.
14. **Centralized GPIO definitions**: All pin assignments MUST live exclusively in `include/board_config.h`. Never hardcode GPIO numbers inside library modules. Never finalize GPIO mappings until the hardware schematic is reviewed and approved.
15. **Respect ESP32 pin constraints**: Never assign flash pins (GPIO 6–11); keep analog sensing on **ADC1** (GPIO 32–39) because ADC2 conflicts with Wi-Fi; account for strapping pins (GPIO 0, 2, 5, 12, 15) and input-only pins (GPIO 34–39).

### 3.4 Security & Offline Autonomy
16. **Zero internet dependency**: The controller and web dashboard MUST operate 100% locally without external CDNs, fonts, scripts, or cloud servers.
17. **Zero plaintext credentials**: Never store plaintext passwords in firmware source, frontend bundles, Git history, NVS, or LittleFS. Hash passwords with salted **PBKDF2-HMAC-SHA256** (`mbedtls`) and generate tokens with hardware CSPRNG (`esp_fill_random`).
18. **Least-privilege RBAC & CSRF**: Enforce server-side authentication, role authorization (`admin`, `operator`, `viewer`), session expiration, rate limiting, and CSRF protection on every protected REST endpoint and WebSocket connection.
19. **No irreversible hardware security writes**: Never burn ESP32 eFuses, enable Secure Boot, or enable Flash Encryption without explicit written user approval.
20. **No direct public internet exposure**: Design for LAN/local AP operation; future cloud connectivity (Phase 19) must use outbound TLS client connections only.

### 3.5 Frontend Dashboard Discipline
21. **Strict TypeScript**: Enable `"strict": true` in `dashboard/tsconfig.json`. No `any` escapes in domain models or API clients.
22. **Browser-side rendering**: All water-wave SVG/CSS animations and Chart.js visualizations execute strictly in the client browser, never on the ESP32.
23. **Partition size validation**: Every dashboard production build MUST validate total compressed asset size against the configured LittleFS web partition budget before deployment.

### 3.6 Testing, Deployment & Honesty
24. **Automated tests required**: Write Unity unit tests for firmware logic (host `native` where hardware-independent + `esp32dev` integration) and Vitest + Playwright tests for the dashboard.
25. **Never flash hardware unapproved**: Never run `pio run -t upload`, `pio run -t uploadfs`, or `pio run -t erase` against physical hardware without explicit user approval.
26. **Honest verification claims**: Never claim physical hardware verification based solely on compilation, unit tests, or simulation. Clearly separate compile-time, unit-test, simulated, and bench-hardware verification results.

---

## 4. Target Repository Structure

Extend the existing PlatformIO project incrementally according to the active phase:

```text
tankview device v2/
├── platformio.ini          # PlatformIO configuration (modify only with approval)
├── AGENTS.md               # This engineering contract
├── README.md               # Project overview & quickstart (planned)
├── CHANGELOG.md            # Release history (planned)
├── .gitignore
├── include/                # Shared compile-time headers (board_config.h, app_config.h, version.h)
├── src/                    # Firmware entry point (main.cpp) & FreeRTOS task wiring
├── lib/                    # Modular private firmware libraries:
│   ├── Board/              # HAL: GPIO, ADC, I2C, SPI, UART, PCNT, Relays, RTC, FRAM, Expander
│   ├── Sensors/            # Individual sensor drivers behind universal ISensor interface
│   ├── SensorManager/      # Sampling scheduler, filtering, calibration, fusion, fault detection
│   ├── PumpController/     # Deterministic pump FSM, mode arbitration, anti-short-cycle
│   ├── SafetyManager/      # Independent interlocks, fault latching, hardware E-stop/overflow
│   ├── PredictionEngine/   # EWMA fill-rate, consumption profiling, virtual level, fallback
│   ├── StorageManager/     # NVS, LittleFS (datafs), optional FRAM, schema versioning
│   ├── ConnectivityManager/# Wi-Fi STA/AP, provisioning, mDNS, future BLE & Firebase
│   ├── WebServer/          # HTTP/HTTPS REST API, WebSocket hub, static gzipped asset serving
│   ├── Authentication/     # PBKDF2-HMAC-SHA256, sessions, RBAC, CSRF, rate-limit, audit
│   ├── Telemetry/          # Snapshot builder, bounded ring buffer, JSON/WS serializer
│   └── Diagnostics/        # Health metrics, pump degradation, watchdog & crash telemetry
├── data/                   # Generated static web assets for LittleFS `buildfs`/`uploadfs`
├── dashboard/              # Preact + TypeScript + Vite + Tailwind + Chart.js web app
├── test/                   # PlatformIO Unity tests (native & target)
├── scripts/                # Dashboard build/pack/size-check scripts & PIO hooks
├── hardware/               # Schematics, datasheets, pinouts, BOM
├── simulator/              # Telemetry/sensor/tank physics simulator for testing
└── docs/                   # Architecture, requirements, specs, roadmap, progress
```

---

## 5. Standard Commands

### Firmware (PlatformIO)
```bash
# Compile firmware
~/.platformio/penv/bin/pio run

# Run host/native unit tests (once [env:native] is approved & added)
~/.platformio/penv/bin/pio test -e native

# Run on-target unit tests (requires hardware & approval)
~/.platformio/penv/bin/pio test -e esp32dev

# Build LittleFS filesystem image (once LittleFS is configured)
~/.platformio/penv/bin/pio run -t buildfs

# NEVER run without explicit user approval:
# ~/.platformio/penv/bin/pio run -t upload
# ~/.platformio/penv/bin/pio run -t uploadfs
# ~/.platformio/penv/bin/pio device monitor
```

### Dashboard (starting Phase 11)
```bash
cd dashboard && npm run dev
cd dashboard && npm run test
cd dashboard && npm run build
```

---

## 6. Git Commit Convention

Use Conventional Commits format:

```text
<type>: <short imperative description>
```

Allowed `<type>` values:
- `feat`: new firmware/dashboard capability
- `fix`: bug fix or safety defect correction
- `docs`: architecture, requirements, roadmap, specs, or `AGENTS.md` updates
- `refactor`: structural improvement without behavior change
- `test`: unit, integration, or E2E tests
- `build`: `platformio.ini`, Vite, partition table, or packaging script changes
- `security`: authentication, TLS, CSRF, RBAC, or hardening changes
- `perf`: memory, flash, or latency optimization
- `chore`: maintenance, `.gitignore`, tooling

---

## 7. Phase Execution Protocol

Before starting any phase:
1. Read `AGENTS.md` and `docs/progress.md`.
2. Confirm all blocking decisions for the phase are resolved and approved.
3. Implement strictly within the scope of the active phase.
4. Run `pio run` (and relevant unit/dashboard tests) to verify zero regressions.
5. Update `docs/progress.md` with actual verification results, memory/flash deltas, and newly discovered risks.
6. Present a concise phase summary and proposed commit message, then wait for user approval before advancing to the next phase.
