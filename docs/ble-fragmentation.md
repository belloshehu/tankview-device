# TankView 2.0 — BLE Variable ATT MTU & Bounded Fragmentation (Phase 15)

## 1. Variable ATT MTU Support (`23 .. 247 B`)

Mobile OSes differ significantly (Android requires explicit `requestMTU(247)` while iOS negotiates automatically in CoreBluetooth and older/constrained stacks may remain at `23 B`). TankView 2.0 **never assumes a large MTU**:

$$\text{usableChunkBytes} = \text{clamp}(\text{attMtu}, 23, 247) - 3_{\text{ATT}} - 6_{\text{FragHdr}}$$

| Negotiated ATT MTU | ATT Payload | Usable Chunk / Fragment | Fragments for `188 B` Logical Msg |
|---:|---:|---:|---:|
| `23 B` (Mandatory Default) | `20 B` | **`14 B`** | `14` fragments |
| `64 B` | `61 B` | **`55 B`** | `4` fragments |
| `247 B` (Preferred) | `244 B` | **`238 B`** | `1` fragment |

## 2. Bounded Reassembly Safety Guarantees (`BleReassembler`)

- **Static Buffer Only**: Fixed `1,032 B` (`8 B` logical header + `1,024 B` max body) inside `BleReassembler` — **zero heap allocation based on untrusted lengths**.
- **Strict Validation**: Enforces `version == 1`, `fragCount in [1..64]`, `FIRST` flag on fragment `0`, exact sequential `fragIndex`, matching `msgId`, bitmap duplicate detection, `LAST` flag on final fragment, and `bodyLen == remainingBytes`.
- **Reassembly Timeout**: Incomplete multi-fragment messages automatically expire and reset after `BLE_REASSEMBLY_TIMEOUT_MS` (`5,000 ms`).
- **Verified**: Tested across MTU `23`, `64`, `247`, out-of-order, duplicate, unsupported version, and timeout cases in `test_ble_protocol_and_fragmentation` and `mobile-ble-reference/tests/protocol.test.mjs`.
