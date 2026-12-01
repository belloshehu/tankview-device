# TankView 2.0 — Secure BLE Wi-Fi Provisioning (Phase 15)

`BleProvisioningAdapter` reuses the existing Phase 8 `WiFiManager` and `ProvisioningManager` without creating a separate credential store.

```mermaid
sequenceDiagram
    participant App as Mobile App (Admin/Authorized LESC Session)
    participant BLE as BleProvisioningAdapter
    participant WIFI as WiFiManager + ProvisioningManager

    App->>BLE: MSG_WIFI_STATUS_REQ (PERM_NETWORK_READ)
    BLE-->>App: MSG_WIFI_STATUS_RSP (state, SSID, IP, RSSI — NEVER password!)
    App->>BLE: MSG_WIFI_SCAN_REQ (PERM_NETWORK_CONFIGURE)
    BLE->>WIFI: requestAsyncScan() &amp; getCachedScanResults(&lt;= 8)
    BLE-->>App: MSG_WIFI_SCAN_RSP (bounded SSID/RSSI/security list)
    App->>BLE: MSG_WIFI_PROV_SET_REQ (SSID + password over LESC link)
    BLE->>WIFI: submitCredentials() -> verify candidate STA first
    BLE->>BLE: CryptoRng::secureZero(password) immediately!
    BLE-->>App: MSG_WIFI_PROV_STATUS (PROV_VERIFYING_STA)
    Note over WIFI: Preserves previous valid credentials if STA verification fails!
```

- **Zero Plaintext Leakage**: Credentials are accepted only over an encrypted LESC + `PERM_NETWORK_CONFIGURE` session, zeroed immediately after handoff, and stored passwords are **never** returned in any response or log.
