# TankView 2.0 — Physical Pairing Authorization Workflow (Phase 15)

```mermaid
sequenceDiagram
    participant User as Operator (at Controller)
    participant GLCD as ST7567 GLCD + SW1/SW2
    participant BLE as BleManager + BleSecurityManager
    participant Phone as TankView Mobile App (OS BLE Stack)

    User->>GLCD: Connectivity -> Bluetooth -> Pair device
    GLCD->>BLE: openPhysicalPairingWindow(120s) [PHYS_OP_BLE_PAIRING]
    BLE->>BLE: CSPRNG 6-digit Passkey [100000..999999]
    BLE-->>GLCD: Render Passkey + Countdown (never logged / never over HTTP)
    Phone->>BLE: Scan SVC_TELEMETRY -> Connect TankView-&lt;HEX&gt;
    Phone->>BLE: Initiate LESC MITM Pairing
    BLE-->>Phone: Passkey Challenge (onTransportPasskeyRequest)
    User->>Phone: Enter 6-digit Passkey shown on GLCD
    Phone<<->>BLE: LESC Encrypted + Bonded Link Established
    BLE->>BLE: Close Pairing Window Immediately &amp; Store Bond (max 4)
    Phone->>BLE: MSG_AUTH_LOGIN_REQ (username + password over LESC)
    BLE-->>Phone: MSG_AUTH_LOGIN_RSP (RBAC Role + Permission Mask + Session TTL)
```

- Unrestricted pairing is **never** left permanently open.
- Critical safety alerts on the GLCD (`CRITICAL_FAULT_ALERT`) immediately override the Bluetooth pairing screen.
