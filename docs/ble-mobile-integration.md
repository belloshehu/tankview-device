# TankView 2.0 — React Native (`react-native-ble-plx`) Integration & Legacy Compatibility (Phase 15)

## 1. Mobile Reference Package (`mobile-ble-reference/`)

Because the external TankView React Native repository is outside this workspace (no claims are made that the production mobile app was modified), Phase 15 provides a tested, zero-dependency TypeScript reference package in `mobile-ble-reference/`:

- `mobile-ble-reference/src/uuids.ts` — Fixed 128-bit GATT UUIDs mirroring `lib/Ble/BleUuidRegistry.h`.
- `mobile-ble-reference/src/types.ts` — Expo/Metro/Babel-safe `as const` message/error/command enums (avoids `const enum` which breaks Metro).
- `mobile-ble-reference/src/protocol.ts` — Explicit little-endian `Uint8Array` + Base64 codec, decoding `0xFFFF` float-switch levels as `null`.
- `mobile-ble-reference/src/fragmentation.ts` — MTU `23..247` chunker & bounded `1,024 B` reassembler.
- `mobile-ble-reference/src/client.ts` — Complete `TankViewBleReferenceClient` example for `react-native-ble-plx` (scan filtered by `SVC_TELEMETRY`, connect, Android `requestMTU(247)` vs iOS auto-MTU, discover services, read Device Info, subscribe notifications/indications, login, send authorized command, correlate async result, disconnect).
- `mobile-ble-reference/tests/protocol.test.mjs` — Verified `3/3` PASS via `node --test`.

## 2. Expo & Platform Notes (Android vs. iOS)

- **Expo Development Builds Required**: Standard **Expo Go** does **not** include native `react-native-ble-plx` binaries; use `expo prebuild` / EAS Development Builds with the `react-native-ble-plx` config plugin.
- **Android**: Request `BLUETOOTH_SCAN`, `BLUETOOTH_CONNECT` (API 31+) or `ACCESS_FINE_LOCATION` (API <= 30); call `device.requestMTU(247)` explicitly after `discoverAllServicesAndCharacteristics()`. OS triggers the LESC passkey prompt automatically on the first encrypted write (`CHR_SECURITY_RX`).
- **iOS**: Add `NSBluetoothAlwaysUsageDescription` in `Info.plist`. CoreBluetooth negotiates MTU automatically and prompts for the 6-digit passkey when writing to an authenticated characteristic.

## 3. Legacy TankView BLE Compatibility (`docs/ble-legacy-compatibility.md`)

No prior/legacy TankView v1 BLE UUIDs, GATT tables, or firmware sources exist in this repository. Therefore:
- TankView 2.0 establishes **Protocol v1** (`BLE_PROTOCOL_VERSION = 1`) with explicit version headers (`version` byte in every fragment + `CHR_TANKVIEW_DISCOVERY` min/max protocol version bytes).
- Future protocol revisions can negotiate cleanly without silent breakage, and TankView 2.0 intentionally declines to support unauthenticated legacy pump control.
