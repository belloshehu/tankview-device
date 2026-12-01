# TankView 2.0 — BLE Communication Protocol & Message Format (Phase 15)

## 1. Encoding Choice & Compatibility Rules

- **Format**: Explicit **little-endian compact binary encoding** (`lib/Ble/BleProtocol.h/.cpp` & `mobile-ble-reference/src/protocol.ts`).
- **Why Compact Binary**: Zero external CBOR/Protobuf/JSON parser overhead, zero compiler struct padding (`memcpy` of C++ structs is strictly forbidden), compact enough for default `23 B` ATT MTU, and trivial to implement with `Uint8Array` + Base64 in `react-native-ble-plx`.
- **Protocol Version**: Current `v1` (`BLE_PROTOCOL_VERSION = 1`). Unsupported versions are deterministically rejected with `ERR_UNSUPPORTED_VERSION (0x01)`.
- **Numeric Scaling & Unknown Sentinels**:
  - Percentages: `uint16_t` in tenths of percent (`0..1000` = `0.0%..100.0%`); **`0xFFFF` = unknown / not applicable** (mandatory for binary float switches!).
  - Volumes: `uint32_t` in tenths of liters; **`0xFFFFFFFF` = unknown / not applicable**.
  - Signed RSSI / temperatures: `int16_t`; **`-32768 (0x8000)` = unknown**.
  - Strings: 1-byte length prefix (`0..255`) followed by UTF-8 bytes (no trailing NUL on the wire).

## 2. Two-Layer Wire Envelope

### Layer 1 — Per-GATT-Packet Fragment Header (`6 bytes`)
| Byte Offset | Field | Type | Description |
|---:|---|---|---|
| `0` | `version` | `uint8` | Protocol version (`1`) |
| `1` | `flags` | `uint8` | Bit `0`: `FIRST`, Bit `1`: `LAST`, Bit `2`: `INDICATE` |
| `2` | `fragIndex` | `uint8` | `0 .. fragCount - 1` |
| `3` | `fragCount` | `uint8` | `1 .. 64` |
| `4..5` | `msgId` | `uint16 LE` | Logical message identifier |
| `6..N` | `chunk` | `bytes` | Slice of Layer 2 logical message (`<= MTU - 9` bytes) |

### Layer 2 — Reassembled Logical Message (`8-byte header + 0..1024 B body`)
| Byte Offset | Field | Type | Description |
|---:|---|---|---|
| `0` | `msgType` | `uint8` | `BleMsgType` (`0x01..0x7F`) |
| `1` | `subCode` | `uint8` | Optional subcode or `BleErrorCode` on `MSG_ERROR_RSP` |
| `2..3` | `reqId` | `uint16 LE` | Application request correlation ID |
| `4..5` | `seq` | `uint16 LE` | Monotonic sequence number |
| `6..7` | `bodyLen` | `uint16 LE` | Exact validated payload length (`<= 1024 B`) |
| `8..` | `body` | `bytes` | Explicit field-by-field binary payload |

## 3. Structured Error Codes (`BleErrorCode`)

`0x00 OK`, `0x01 UNSUPPORTED_VERSION`, `0x02 MALFORMED_FRAME`, `0x03 OVERSIZED_PAYLOAD`, `0x04 BAD_FRAGMENT`, `0x05 REASSEMBLY_TIMEOUT`, `0x06 LINK_NOT_ENCRYPTED`, `0x07 UNAUTHENTICATED`, `0x08 UNAUTHORIZED`, `0x09 SESSION_EXPIRED`, `0x0A PAIRING_CLOSED`, `0x0B BOND_STORAGE_FULL`, `0x0C BOND_NOT_FOUND`, `0x0D INVALID_CREDENTIALS`, `0x0E RATE_LIMITED`, `0x0F DUPLICATE_COMMAND`, `0x10 COMMAND_EXPIRED`, `0x11 CONFIG_CONFLICT`, `0x12 SAFETY_REJECTED`, `0x13 RESOURCE_RESTRICTED`, `0x14 TRANSFER_BUSY`, `0x15 NOT_FOUND`, `0x16 INVALID_PARAM`, `0x17 INTERNAL`.
