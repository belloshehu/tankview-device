# TankView 2.0 — mDNS Local Network Discovery (Phase 8)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 8 Implemented (Mock-Verified — Real LAN mDNS Resolution Pending Phase 18)  
**Primary Implementation**: `lib/NetworkDiscovery/MdnsService.h`, `MdnsService.cpp`

---

## 1. Architecture & Mockable Provider Interface

`MdnsService` decouples lifecycle management and hostname conflict handling from the ESP32 `ESPmDNS` library through `IMdnsProvider`:
- **Target (`Esp32MdnsProvider`)**: Uses Arduino-ESP32's built-in `MDNS.begin()`, `MDNS.end()`, `MDNS.addService()`, and `MDNS.addServiceTxt()`.
- **Host Native (`MockMdnsProvider`)**: Simulates normal registration, hostname collision fallback, and clean stop/restart inside `test_wifi_manager_and_states`.

---

## 2. Lifecycle & Hostname Conflict Fallback

1. **Start Trigger**: `MdnsService::start(hostname)` starts automatically inside `NetworkTask` once STA attains `NET_CONNECTED` with a valid local IP (when `cfg.mdnsEnabled == true`).
2. **Hostname Validation**: Enforces strict RFC-1123 compliance (`DeviceIdentityService::validateHostname()`).
3. **Conflict Handling**: If primary `<hostname>.local` registration fails (collision on LAN), `MdnsService` automatically retries with `-2` suffix (`<hostname>-2.local`) and records `activeHostname_` in `NetworkTelemetrySnapshot`.
4. **Clean Restart & Shutdown**: Automatically stops on STA disconnect (`NET_DISCONNECTED` / `NET_DISABLED`) and restarts cleanly if the hostname changes or STA reconnects.
5. **Graceful Failure**: An mDNS failure sets `mdnsActive = false` in telemetry without affecting IP connectivity, pump control, or safety.

---

## 3. Phase 9 Web Server Discovery Hooks

`MdnsService` already exposes `advertiseHttpService(uint16_t port, const char* deviceId, const char* fwVersion)` which advertises:
- Service: `_http._tcp` (port `80`, or `_https._tcp` in Phase 10)
- TXT records: `id=<TV-XXXXXX>`, `fw=<version>`, `model=tankview-v2`

Phase 8 does **not** advertise `_http._tcp` during normal STA operation because the Phase 9 embedded web server is not active yet; Phase 9 simply invokes `advertiseHttpService(80, ...)` once its server starts.
