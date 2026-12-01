# TankView 2.0 — Consolidated BLE GATT Service Registry (Phase 15)

To minimize NimBLE GATT attribute table RAM on the `0 B` PSRAM ESP32 while preserving clean functional and security boundaries, TankView 2.0 consolidates all mobile operations into **5 GATT services** defined in `lib/Ble/BleUuidRegistry.h`.

```mermaid
flowchart TB
    SERVER["TankView 2.0 GATT Server<br/>Advertising Name: TankView-&lt;HEX&gt;<br/>Max Connections: 1 | MTU: 23..247"]

    S1["1. Device Information Service (0x180A)<br/>Public Read-Only<br/>Manufacturer, Model, Serial, HW/FW Rev,<br/>TankView Discovery (Proto/Caps/Profiles)"]
    S2["2. Telemetry &amp; Events (7a6b0100-...)<br/>Advertised Primary UUID<br/>Telemetry Notify | Event Indicate | Sub Ctrl (ENC+AUTH)"]
    S3["3. Control &amp; Configuration (7a6b0200-...)<br/>Pump, Sensor, Calibration, Tank/Pump Config, Wi-Fi Prov<br/>Control RX (WRITE+ENC+AUTH) | Result Indicate"]
    S4["4. Historical Data Transfer (7a6b0300-...)<br/>Single Active Bounded Cursor Stream<br/>History Ctrl (WRITE+ENC+AUTH) | History Data Notify"]
    S5["5. Security &amp; Session (7a6b0400-...)<br/>RBAC App Auth + Bond Management<br/>Security RX (WRITE+ENC+AUTH) | Security Rsp Indicate"]

    SERVER --> S1
    SERVER --> S2
    SERVER --> S3
    SERVER --> S4
    SERVER --> S5
```

## Service & Characteristic Access Policy

| Service | Characteristic | Properties | Link Security | App RBAC Required |
|---|---|---|---|---|
| `0x180A` Device Info | `2A29`/`2A24`/`2A25`/`2A27`/`2A26`, `7a6b0001` Discovery | `READ` | Open (Public non-sensitive only) | None |
| `7a6b0100` Telemetry | `7a6b0101` Telemetry Notify | `NOTIFY` | LESC Encrypted | Authenticated Session |
| `7a6b0100` Telemetry | `7a6b0102` Critical Event Indicate | `INDICATE` | LESC Encrypted | Authenticated Session |
| `7a6b0100` Telemetry | `7a6b0103` Subscription Control | `WRITE \| WRITE_ENC \| WRITE_AUTHEN` | LESC MITM | Authenticated Session |
| `7a6b0200` Control & Config | `7a6b0201` Control/Config/Calib/WiFi RX | `WRITE \| WRITE_ENC \| WRITE_AUTHEN` | LESC MITM | Granular Role Permission |
| `7a6b0200` Control & Config | `7a6b0202` Async Result Indicate | `INDICATE` | LESC Encrypted | Authenticated Session |
| `7a6b0300` History Transfer | `7a6b0301` Transfer Control | `WRITE \| WRITE_ENC \| WRITE_AUTHEN` | LESC MITM | `PERM_HISTORY_READ` |
| `7a6b0300` History Transfer | `7a6b0302` History Data Notify | `NOTIFY` | LESC Encrypted | `PERM_HISTORY_READ` |
| `7a6b0400` Security & Session | `7a6b0401` Security RX | `WRITE \| WRITE_ENC \| WRITE_AUTHEN` | LESC MITM | Challenge/Login or Admin |
| `7a6b0400` Security & Session | `7a6b0402` Security Response Indicate | `INDICATE` | LESC Encrypted | Encrypted Link |
