# TankView 2.0 — Network State Machine & Automatic Reconnection (Phase 8)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 8 Implemented  
**Primary Implementation**: `lib/WiFiManager/WiFiTypes.h`, `WiFiManager.h`, `WiFiManager.cpp`

---

## 1. Independent STA & AP State Tracking

To avoid ambiguous combined states during simultaneous `AP_STATION` provisioning or local-AP fallback, `WiFiManager` tracks three explicit, orthogonal state variables:
1. **Overall Orchestration State (`NetworkState`)**: `NET_DISABLED`, `NET_INITIALIZING`, `NET_UNPROVISIONED`, `NET_PROVISIONING`, `NET_SCANNING`, `NET_CONNECTING`, `NET_CONNECTED`, `NET_DISCONNECTED`, `NET_RECONNECT_WAIT`, `NET_CONNECTION_FAILED`, `NET_ACCESS_POINT_ACTIVE`.
2. **Station Link State (`StaLinkState`)**: `STA_OFF`, `STA_IDLE`, `STA_CONNECTING`, `STA_ASSOCIATED_NO_IP`, `STA_CONNECTED`, `STA_DISCONNECTED`, `STA_FAILED`.
3. **SoftAP Link State (`ApLinkState`)**: `AP_OFF`, `AP_PROVISIONING_ACTIVE`, `AP_LOCAL_ACTIVE`.

---

## 2. Deterministic Network State Transitions

```mermaid
stateDiagram-v2
    [*] --> NET_INITIALIZING
    NET_INITIALIZING --> NET_DISABLED: Mode == WIFI_DISABLED
    NET_INITIALIZING --> NET_UNPROVISIONED: No Stored Credentials
    NET_INITIALIZING --> NET_CONNECTING: Stored Credentials Present
    NET_INITIALIZING --> NET_ACCESS_POINT_ACTIVE: Mode == ACCESS_POINT

    NET_UNPROVISIONED --> NET_PROVISIONING: First-Boot Policy / User Trigger
    NET_PROVISIONING --> NET_SCANNING: Async Scan Requested
    NET_SCANNING --> NET_PROVISIONING: Scan Complete / Failed
    NET_PROVISIONING --> NET_CONNECTING: Verify Candidate Credentials (AP_STATION)
    NET_PROVISIONING --> NET_UNPROVISIONED: Timeout / Cancel (No Saved Creds)
    NET_PROVISIONING --> NET_CONNECTING: Timeout / Cancel (Saved Creds Exist)

    NET_CONNECTING --> NET_CONNECTED: EVT_STA_GOT_IP (Valid Local IP)
    NET_CONNECTING --> NET_CONNECTION_FAILED: AUTH_FAILED / Max Failures
    NET_CONNECTING --> NET_RECONNECT_WAIT: Timeout / DHCP Fail (Backoff)

    NET_CONNECTED --> NET_DISCONNECTED: Link Lost / Router Reboot
    NET_DISCONNECTED --> NET_RECONNECT_WAIT: Schedule Bounded Backoff
    NET_RECONNECT_WAIT --> NET_CONNECTING: Backoff Elapsed / Manual Reconnect
    NET_CONNECTION_FAILED --> NET_CONNECTING: Manual Reconnect / New Credentials

    NET_CONNECTED --> NET_PROVISIONING: Explicit User Re-Provisioning
    NET_CONNECTED --> NET_DISABLED: DISABLE_WIFI Command
    NET_DISABLED --> NET_INITIALIZING: ENABLE_WIFI Command
```

---

## 3. Bounded Exponential-Backoff Automatic Reconnection

TankView handles intermittent power/router outages gracefully **without** blocking control loops, **without** thrashing the Wi-Fi radio, **without** rebooting the ESP32, and **without** auto-opening an unrestricted AP when valid credentials exist.

```mermaid
flowchart TD
    LOST["STA Disconnect / Timeout / DHCP Fail"] --> CAND{"Active Candidate\nProvisioning Test?"}
    CAND -- Yes --> PRESERVE["Abort Candidate Test\nReturn to NET_PROVISIONING\nPreserve Previous Credentials"]
    CAND -- No --> AUTH{"Disconnect Reason ==\nREASON_AUTH_FAILED?"}
    AUTH -- Yes --> HALT["Set authFailureHalted = true\nEnter NET_CONNECTION_FAILED\nStop Blind Retries\nDo NOT Auto-Open Unrestricted AP"]
    AUTH -- No --> CAP{"autoReconnectEnabled AND\nconsecutiveFailures <= 10?"}
    CAP -- No --> FAIL["Enter NET_CONNECTION_FAILED\nAwait Manual Reconnect or GLCD Provisioning"]
    CAP -- Yes --> BACKOFF["Compute Bounded Backoff:\n5s -> 10s -> 20s -> 40s -> 80s -> 160s -> max 300s"]
    BACKOFF --> WAIT["Enter NET_RECONNECT_WAIT\nPump & Safety Unaffected on Core 1"]
    WAIT --> TIMER{"nowMs >= nextReconnectMs\n(Rollover-Safe Check)?"}
    TIMER -- No --> WAIT
    TIMER -- Yes --> RETRY["Increment reconnectCount\nStart Non-Blocking STA Connect (20 s Timeout)"]
```

### Key Reconnection Parameters (`include/app_config.h`)

| Parameter | Value | Purpose |
|---|---:|---|
| `WIFI_STA_CONNECT_TIMEOUT_MS` | `20,000 ms` | Distinguishes association timeout (`REASON_CONNECT_TIMEOUT`) vs. DHCP timeout (`REASON_DHCP_FAILED`) |
| `WIFI_RECONNECT_BASE_SEC` | `5 s` | Initial backoff delay after first disconnect |
| `WIFI_RECONNECT_MAX_SEC` | `300 s` (`5 min`) | Upper cap on exponential backoff interval |
| `WIFI_MAX_CONSECUTIVE_FAILURES` | `10` | Caps consecutive automatic retry attempts before resting in `NET_CONNECTION_FAILED` |
| `WIFI_MIN_SCAN_INTERVAL_MS` | `10,000 ms` | Minimum cooldown between async Wi-Fi scans (`<= 16` cached results) |

---

## 4. Network Command Handling (12 Validated Commands)

All state changes requested from the GLCD UI, provisioning flow, or future Phase 9 REST/BLE interfaces pass through `WiFiManager::executeCommand(const NetworkCommand&)`, which enforces `authorized == true` and current-state checks before acting:

`ENABLE_WIFI`, `DISABLE_WIFI`, `START_PROVISIONING`, `STOP_PROVISIONING`, `SCAN_NETWORKS`, `CONNECT_NETWORK`, `DISCONNECT_NETWORK`, `RECONNECT_NETWORK`, `UPDATE_STATIC_IP`, `UPDATE_HOSTNAME`, `RESET_NETWORK_CONFIG`, `TRIGGER_NTP_SYNC`.
