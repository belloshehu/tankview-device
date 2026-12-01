# TankView 2.0 — BLE Legacy Compatibility Assessment (Phase 15)

## 1. Repository Audit Findings

An audit of the TankView 2.0 repository confirmed that **no prior/legacy TankView v1 BLE UUIDs, GATT tables, or firmware sources are present in this workspace**.

## 2. Protocol Versioning & Forward-Compatibility Strategy

- **Baseline Protocol v1**: TankView 2.0 establishes explicit Protocol v1 (`BLE_PROTOCOL_VERSION = 1`) with:
  1. A mandatory `version` byte in every 6-byte fragment header (`BleProtocol.h`).
  2. Public `protocolVersion` and `minProtocolVersion` fields in `CHR_TANKVIEW_DISCOVERY` (`7a6b0001-8e4c-4d91-9b3e-010203040500`) and manufacturer advertising data (`[0x54, 0x56, protoVer, pairingFlag, capMask]`).
  3. Deterministic rejection (`ERR_UNSUPPORTED_VERSION = 0x01`) for incompatible clients rather than undefined binary parsing.
- **Security Policy**: TankView 2.0 intentionally refuses to expose unauthenticated or unencrypted legacy pump-control characteristics even if legacy mobile code exists elsewhere. Any future v1-to-v2 mobile migration should inspect `SVC_TELEMETRY` (`7a6b0100-...`) and `CHR_TANKVIEW_DISCOVERY` during scan/discovery to branch cleanly between legacy hardware and TankView 2.0.
