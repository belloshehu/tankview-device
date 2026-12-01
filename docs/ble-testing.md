# TankView 2.0 — Phase 15 BLE Verification & Testing Matrix

## 1. Automated Verification Executed (`[MEASURED / VERIFIED]`)

| Suite / Command | Scope | Result | Evidence Type |
|---|---|---|---|
| `test_ble_protocol_and_fragmentation` | Variable ATT MTU `23`/`64`/`247` roundtrip, out-of-order/duplicate/bad-version/timeout rejection, float-switch non-fabrication (`0xFFFF`) | **PASS (`3/3`)** | Host `native` Unity |
| `test_ble_security_and_bonds` | Unencrypted/Just Works link rejection, physical GLCD pairing window gate, LESC 6-digit passkey, bonded-without-login rejection, RBAC (`VIEWER` vs `OPERATOR`/`ADMIN`), offline monotonic session expiry, bond-full no-silent-overwrite, authorized revocation & ownership transfer wipe | **PASS (`2/2`)** | Host `native` Unity |
| `test_ble_integration_and_stress` | Full 10-state lifecycle, `TankView-<HEX>` identity, single-client limit, `CommandGateway` (`GSRC_BLE`), calibration pump inhibition, `ResourceManager` `PRESSURE_CRITICAL` graceful suspension & hysteresis recovery, GLCD `CRITICAL_FAULT_ALERT` override, 20-cycle connect/disconnect stress | **PASS (`2/2`)** | Host `native` Unity |
| Full Firmware Regression (`pio test -e native`) | All **`50/50` Unity suites (`172/172` tests)** | **PASS (`172/172`, `00:03:19.748`)** | Host `native` Unity |
| `mobile-ble-reference/tests/protocol.test.mjs` | MTU `23` Base64 roundtrip, float `null` decoding, malformed/version rejection | **PASS (`3/3`)** | Node v25 native test |
| Web Dashboard (`tsc`, `eslint`, Vitest, `build_dashboard.mjs`) | `12/12` Vitest suites (`54/54` tests) incl. BLE Diagnostics card & `MOBILE` profile; `91.16 KiB` staged (`47.5%` of `192 KiB` `webui`) | **PASS (`54/54`)** | Host Vitest + build |
| `bash scripts/test_api_contract.sh` | OpenAPI 3.1 + 30 verified REST routes | **PASS** | Contract script |

## 2. Pending Physical Hardware Verification (`[PENDING PHYSICAL HARDWARE — PHASE 18]`)

- Physical ESP32 BLE RF advertising, Android (`react-native-ble-plx` `requestMTU(247)`) and iOS CoreBluetooth LESC MITM passkey pairing interoperability.
- On-device runtime `freeHeapBytes`, `minimumFreeHeapBytes`, `largestFreeBlockBytes`, and FreeRTOS task stack high-water marks under BLE + Wi-Fi coexistence.
- Oscilloscope Core 1 control-loop timing jitter during active BLE notifications + Wi-Fi WebSocket streaming.
