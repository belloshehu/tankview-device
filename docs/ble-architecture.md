# TankView 2.0 — Bluetooth Low Energy (BLE) Architecture (Phase 15)

## 1. Overview & Library Selection

Phase 15 adds offline, secure Bluetooth Low Energy communication between the TankView 2.0 ESP32 controller and the React Native (`react-native-ble-plx`) mobile application without requiring Wi-Fi, internet connectivity, or Firebase.

- **Selected Stack**: **`h2zero/NimBLE-Arduino @ 1.4.3`** (pinned in `platformio.ini`; verified compatible with `espressif32 @ 6.8.1` / Arduino-ESP32 `2.0.17` / ESP-IDF `v4.4.7`).
- **Why NimBLE over Bluedroid**: Bluedroid consumes `~500+ KiB` Flash and `~100+ KiB` DRAM, which is infeasible on the confirmed `4 MiB` Flash / `0 B` PSRAM ESP32. NimBLE Peripheral-only (`CONFIG_BT_NIMBLE_ROLE_CENTRAL_DISABLED`, `CONFIG_BT_NIMBLE_ROLE_OBSERVER_DISABLED`, `CONFIG_BT_NIMBLE_MAX_CONNECTIONS=1`, `CONFIG_BT_NIMBLE_MAX_BONDS=4`, `CONFIG_BT_NIMBLE_LOG_LEVEL=5`, `CONFIG_NIMBLE_CPP_LOG_LEVEL=0`, `CONFIG_BT_NIMBLE_PINNED_TO_CORE=0`) minimizes both Flash and DRAM while supporting LE Secure Connections + MITM passkey + bonding. Bluetooth Classic memory is released on boot via `esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT)`.
- **Zero New Application Tasks**: `BleManager::tick()` executes inside the existing Core 0 `NetworkTask`, alongside `WebServerManager`. NimBLE callbacks perform bounded queue handoffs only and never execute blocking work or touch Core 1 hardware.

## 2. End-to-End BLE Communication Architecture

```mermaid
flowchart TB
    APP["React Native Mobile App<br/>(Expo Dev Build + react-native-ble-plx)"]

    subgraph Core0["Core 0 — NimBLE Host + Existing NetworkTask (Zero New App Tasks)"]
        NIM["NimBleTransport<br/>(NimBLE-Arduino 1.4.3, Pinned Core 0)"]
        MGR["BleManager<br/>(10-State Lifecycle, Priority Outbound Queue)"]
        PROTO["BleProtocol & BleReassembler<br/>(14B Binary Envelope, MTU 23..247)"]
        SEC["BleSecurityManager<br/>(LESC MITM + GLCD Window + RBAC + 4 Bonds)"]
        POL["BleResourcePolicy<br/>(ResourceManager Admission & Throttling)"]
        ADAPT["Zero-Duplication Adapters<br/>(Telemetry / Command / Config / History / WiFi Prov)"]
        NIM <--> MGR
        MGR <--> PROTO
        MGR <--> SEC
        MGR <--> POL
        MGR <--> ADAPT
    end

    subgraph AuthCore["Authoritative Shared Services"]
        GW["CommandGateway (GSRC_BLE)"]
        TELE["TelemetryService"]
        CFG["SensorConfigurationService"]
        AUTH["AuthenticationManager + PhysicalAuth + Audit"]
        STOR["StorageManager (Bounded Cursor)"]
        WIFI["WiFiManager + ProvisioningManager"]
        RES["ResourceManager"]
    end

    subgraph Core1["Core 1 — Isolated Real-Time Control"]
        SAFE["SafetyManager (Non-Bypassable)"]
        PUMP["PumpController (GPIO25 Fail-Safe OFF)"]
        GLCD["MenuManager (Bluetooth Menu + Critical Override)"]
    end

    APP <-->|"LE Secure Connections (MTU 23..247)"| NIM
    ADAPT --> GW
    ADAPT --> TELE
    ADAPT --> CFG
    SEC --> AUTH
    ADAPT --> STOR
    ADAPT --> WIFI
    POL --> RES
    GW --> SAFE --> PUMP
    MGR --> GLCD
```

## 3. BLE Lifecycle State Machine

```mermaid
stateDiagram-v2
    [*] --> DISABLED
    DISABLED --> INITIALIZING : BleManager::init()
    INITIALIZING --> IDLE : NimBLE init OK
    INITIALIZING --> FAULT : Transport init error
    INITIALIZING --> RESOURCE_RESTRICTED : ResourceManager CRITICAL
    IDLE --> ADVERTISING : startAdvertising()
    ADVERTISING --> CONNECTED : Client connected (max 1)
    CONNECTED --> AUTHENTICATING : LESC MITM Encrypted Link OK
    CONNECTED --> DISCONNECTING : Auth timeout (30s) or non-SC link
    AUTHENTICATING --> AUTHORIZED : RBAC user login OK
    AUTHENTICATING --> DISCONNECTING : Auth failure / timeout
    AUTHORIZED --> DISCONNECTING : Client disconnect / logout / CRITICAL pressure
    DISCONNECTING --> ADVERTISING : Cleanup complete & policy allows
    DISCONNECTING --> RESOURCE_RESTRICTED : PRESSURE_CRITICAL
    RESOURCE_RESTRICTED --> ADVERTISING : Hysteresis recovery
```

## 4. Multicore Workload Distribution

```mermaid
flowchart LR
    subgraph C1["Core 1 (Deterministic, Zero Heap, WDT Protected)"]
        S["SensorManager"] --> SF["SafetyManager"] --> PC["PumpController (GPIO25)"]
        UI["GLCD + SW1/SW2 Buttons"]
    end
    subgraph C0["Core 0 (Network, BLE, Storage, Prediction, Auth)"]
        NH["NimBLE Host Task<br/>(CONFIG_BT_NIMBLE_PINNED_TO_CORE=0)"]
        NT["NetworkTask<br/>(WiFi + HTTP/WS + BleManager::tick)"]
        AW["AuthWorker (PBKDF2)"]
        ST["StorageTask"]
        PR["PredictionTask"]
    end
    NT -->|"GSRC_BLE Bounded Queue"| PC
    PC -->|"Copy-Only Snapshot"| NT
    NH -->|"Bounded Callback Enqueue"| NT
```
