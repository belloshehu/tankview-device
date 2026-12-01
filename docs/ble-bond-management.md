# TankView 2.0 — Bounded BLE Bond Management (Phase 15)

## 1. Installed NimBLE Bond Storage Behavior (`NimBLE-Arduino @ 1.4.3`)

- Configured via `-DCONFIG_BT_NIMBLE_MAX_BONDS=4` and `-DCONFIG_BT_NIMBLE_NVS_PERSIST=1`.
- NimBLE persists LTKs and peer identity keys in the ESP32 `nvs` partition (`32 KiB`, `nimble_bond` namespace), surviving reboots independently of `webui` and `datafs`.
- `BleSecurityManager` maintains a synchronized 4-slot metadata table (`BleBondRecord bonds_[4]`) tracking peer address, address type, label, bond uptime, and revocation state.

## 2. Non-Negotiable Bond Protection Policies

1. **No Silent Eviction When Full**: When `getBondCount() >= 4`, any new pairing attempt fails explicitly with `ERR_BOND_STORAGE_FULL` (`0x0B`). Existing trusted devices are **never** silently erased to make room.
2. **Least Privilege**: A bonded peer still starts every connection with zero application privileges until it authenticates via `MSG_AUTH_LOGIN_REQ`.
3. **Authorized Revocation**: Individual revocation (`MSG_BOND_REVOKE_REQ` or GLCD) requires `PERM_SECURITY_CONFIGURE` and calls both `BleSecurityManager::revokeBond()` and `NimBLEDevice::deleteBond()`.
4. **Ownership Transfer & Recovery**: Clearing all bonds (`clearAllTrustedDevices(true)`) requires deliberate physical authorization (GLCD confirmation or ownership transfer) and calls `NimBLEDevice::deleteAllBonds()`, immediately disconnecting any active peer while preserving sensor calibrations, history, and safety lockouts.
