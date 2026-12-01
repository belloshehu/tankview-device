# TankView 2.0 — Wi-Fi Connectivity Architecture (Phase 8)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 8 Implemented (Host Mock & ESP32 Compile Verified — Physical RF/Wi-Fi Bench Validation Pending Phase 18)  
**Primary Implementation**: `lib/WiFiManager/`, `lib/DeviceIdentity/`, `lib/NetworkCredentials/`, `lib/Provisioning/`, `lib/NetworkDiscovery/`, `lib/TimeService/NtpSyncManager.*`

---

## 1. Offline-First & Safety-Isolated Design Mandate

TankView 2.0 operates safely, deterministically, and completely **offline**:
- All sensor polling (`FloatSwitchSensor`, `ResistiveReedSensor`, `PressureHx710Sensor`), fault supervision (`SafetyManager`), pump control (`PumpController`), local GLCD UI (`MenuManager`), historical storage (`StorageManager`), and local statistical learning (`PredictionEngine`) continue uninterrupted whether Wi-Fi is disabled, unprovisioned, disconnected, or actively provisioning.
- **Core Isolation**: The entire Wi-Fi stack (`WiFiManager`, `ProvisioningManager`, `CaptivePortal`, `MdnsService`, `NtpSyncManager`) runs inside **`NetworkTask`** pinned to **Core 0** (Priority `2`, Stack `4,096 B`), while `ControlSafetyTask` retains exclusive ownership of **Core 1** (Priority `4`, TWDT subscribed).
- **Zero Safety Dependency**: Wi-Fi loss, router outages, DHCP failures, DNS failures, or NTP timeouts **never** trigger a critical pump fault, **never** bypass safety interlocks, and **never** reboot the ESP32.
- **Zero External Dependencies**: Uses strictly built-in Arduino-ESP32 `2.0.17` / ESP-IDF `4.4.7` networking components (`WiFi`, `ESPmDNS`, `DNSServer`, `esp_http_server`, `esp_sntp`, `esp_system`).

---

## 2. Wi-Fi Subsystem Architecture

```mermaid
flowchart TB
    subgraph CORE0["Core 0 — NetworkTask (Prio 2, 4096 B, 100 ms + Notify)"]
        WM["WiFiManager\n(Mode Mgr, State Machine, Async Scan,\nExp-Backoff Reconnect, 7-Level Availability)"]
        DRV["IWiFiDriver\n(Esp32WiFiDriver on Target / MockWiFiDriver on Native)"]
        PROV["ProvisioningManager & ProvisioningSession\n(12-Step Flow, CSPRNG Token, Rate Limit, Verify-Before-Commit)"]
        CP["CaptivePortal\n(Compact HTML/CSS/JS via esp_http_server + UDP:53 DNS;\nZERO Pump Control Endpoints)"]
        ID["DeviceIdentityService\n(MAC-Derived TV-XXXXXX, Hostname, AP SSID)"]
        MDNS["MdnsService\n(tankview-xxxxxx.local + Phase 9 _http._tcp Hooks)"]
        NTP["NtpSyncManager\n(Async SNTP -> UTC + Configurable TZ)"]
        CRED["NetworkConfigStore\n(Dual-Slot A/B NVS tv_net + CRC32; Per-Device AP Secret)"]
    end

    subgraph IPC["Thread-Safe InterCoreHub (lib/TaskManagement/)"]
        Q_NC["NetworkCommandQueue (Depth 8)"]
        Q_NE["NetworkEventQueue (Depth 16)"]
        SNAP_N["Copy-Only NetworkTelemetrySnapshot (Zero Secrets)"]
    end

    subgraph OTHER["Existing TankView Subsystems"]
        TS["TimeService (UTC + TZ + Same-Boot Reconstruction)"]
        PE["PredictionEngine (Core 0 — 24h x 2 Buckets on Sync)"]
        UI["DisplayUiTask / MenuManager (Core 0 — Connectivity UI)"]
        C1["ControlSafetyTask (Core 1 — 100% Network Independent)"]
    end

    DRV <--> WM
    ID --> WM & PROV & MDNS
    CRED <--> WM & PROV
    PROV <--> CP
    WM --> MDNS & NTP
    NTP --> TS --> PE
    WM <--> Q_NC & Q_NE
    WM --> SNAP_N --> UI
    UI -- "Start Prov / Reconnect / Toggle / Reset Net" --> Q_NC
    C1 -. "Zero Locks / Zero Network Calls" .- WM
```

---

## 3. Supported Operating Modes & Shared Single-Radio Constraints

| `WiFiOperatingMode` | STA Radio | SoftAP Radio | Primary Use Case |
|---|---|---|---|
| `WIFI_DISABLED` | Off | Off | 100% offline / radio-silent deployments |
| `STATION` | Active | Off | Normal home/industrial LAN operation (default after provisioning) |
| `ACCESS_POINT` | Off | Active (WPA2) | Explicit local-only direct-connection mode without router |
| `AP_STATION` | Active | Active (WPA2) | Time-limited provisioning verification (testing candidate STA credentials while keeping portal browser connected) or explicit local-AP + STA mode |

### Simultaneous `AP_STATION` Operation Flow & ESP32 Single-Radio Channel Reality

On ESP32, SoftAP and STA share a **single 2.4 GHz radio transceiver**. When STA associates with an external router on channel $C$, the ESP32 automatically aligns its SoftAP operating channel to $C$, which can briefly drop or re-sync connected provisioning phones:

```mermaid
sequenceDiagram
    participant Phone as User Phone / Browser
    participant AP as ESP32 SoftAP (192.168.4.1)
    participant STA as ESP32 STA (Single Radio)
    participant Router as Target Wi-Fi Router

    Note over AP,STA: Provisioning Starts (Mode = AP_STATION, AP on Default Channel)
    Phone->>AP: Connect via WPA2-PSK (Per-Device Secret from GLCD)
    Phone->>AP: GET / (or Captive Redirect -> http://192.168.4.1/)
    AP-->>Phone: Minimal Provisioning Page + CSPRNG Session Token
    Phone->>AP: POST /api/prov/connect (token, ssid, pass)
    AP->>STA: beginCandidateStaTest(ssid, pass)
    STA->>Router: Associate & DHCP Request (Radio Shifts to Router Channel)
    Note over Phone,AP: Brief channel-switch blip possible; Phone polls /api/prov/status
    alt STA Succeeds + Valid IP Assigned
        Router-->>STA: STA_GOT_IP (Local LAN IP)
        STA->>AP: Verify-Before-Commit -> Dual-Slot NVS Save
        AP-->>Phone: JSON {stage: CONNECTED, staIp: 192.168.x.y}
        Note over AP: 15 s Confirmation Grace Window
        AP->>AP: Stop SoftAP & CaptivePortal -> Transition to Pure STATION
    else STA Fails (Auth Fail / Timeout / DHCP Fail)
        STA->>AP: Preserve Previous Working Credentials Untouched
        AP-->>Phone: JSON {stage: FAILED, reason: auth_failed | timeout}
    end
```

---

## 4. Seven-Level Network Availability Model

TankView **never** conflates Wi-Fi association with local IP reachability or internet access:

| Level | Enum (`NetworkAvailability`) | Meaning |
|---:|---|---|
| 0 | `RADIO_DISABLED` | Wi-Fi radio explicitly powered down |
| 1 | `RADIO_ENABLED_UNASSOCIATED` | Radio on, scanning/idle/provisioning, not associated to AP |
| 2 | `ASSOCIATED_NO_IP` | Layer-2 STA connected to router, awaiting DHCP or static IP |
| 3 | `LOCAL_IP_ASSIGNED` | Valid IPv4 + gateway assigned; local LAN/mDNS usable, internet state unknown |
| 4 | `LOCAL_NETWORK_REACHABLE` | Local LAN reachability verified (reserved for local gateway/API checks) |
| 5 | `INTERNET_UNAVAILABLE` | Local IP valid, external sync (NTP/cloud) failed or unreachable |
| 6 | `INTERNET_VERIFIED` | External sync confirmed (e.g., valid NTP timestamp received) |

---

## 5. Non-Blocking Driver & Event Callback Architecture

`Esp32WiFiDriver` (`lib/WiFiManager/Esp32WiFiDriver.cpp`) registers a minimal `WiFi.onEvent(...)` handler that **never** calls NVS, LittleFS, GLCD, `SafetyManager`, or `PumpController` inside the ESP-IDF system event task (`sys_evt`). It solely pushes a tiny fixed-size `WiFiDriverEvent` into a bounded FreeRTOS queue (`16` entries) and notifies `NetworkTask`, which drains and processes transitions deterministically inside `WiFiManager::tick()`.

On host `[env:native]`, `MockWiFiDriver` (`lib/WiFiManager/MockWiFiDriver.h`) implements `IWiFiDriver` identically, enabling deterministic unit testing of auth failures, timeouts, DHCP failures, async scans, and AP+STA transitions without physical RF hardware.
