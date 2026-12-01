# TankView 2.0 — Lightweight Captive Portal Specification (Phase 8)

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 8 Implemented (Zero-Framework Compact Portal — Reusable `esp_http_server` Foundation for Phase 9)  
**Primary Implementation**: `lib/Provisioning/CaptivePortal.h`, `CaptivePortal.cpp`

---

## 1. Design Goals & Hard Scope Boundaries

The Phase 8 Captive Portal exists **strictly** for local Wi-Fi provisioning and is **NOT** the production TankView web dashboard (Phases 9–14):
- **Zero External Assets**: Compact self-contained HTML + inline CSS + minimal vanilla JS (`< 2.4 KiB` rendered), zero external CDNs, zero external fonts, zero JS frameworks.
- **Reusable HTTP Foundation**: Built directly on ESP-IDF's **`esp_http_server`** pinned to **Core 0** (`config.core_id = 0`, `stack_size = 4,096 B`, `max_open_sockets = 3`, `lru_purge_enable = true`), establishing the exact server lifecycle that **Phase 9 (Embedded REST API & WebSocket Server)** will extend.
- **Explicit Direct-IP Fallback**: Captive-portal auto-popups vary across iOS, Android, macOS, and Windows. The portal therefore pairs a UDP port `53` wildcard `DNSServer` responder with an always-available direct IP address **`http://192.168.4.1/`**, displayed explicitly on the GLCD `Provisioning Active` screen and in the portal footer.
- **Strict Safety Boundary — ZERO Pump Endpoints**: `CaptivePortal::isAllowedEndpointPath()` enforces an explicit allowlist of provisioning paths only. No pump start/stop, relay toggle, sensor override, or safety reset endpoint exists anywhere in the portal.

---

## 2. Allowed Provisioning Endpoints

| Endpoint | Method | Auth | Purpose |
|---|---|---|---|
| `/` | `GET` | Local AP | Renders compact provisioning HTML form containing current session token, scanned network picker, manual SSID input, WPA2 password field, and `http://192.168.4.1/` fallback |
| `/api/prov/status` | `GET` | Local AP | Returns sanitized JSON (`deviceId`, `hostname`, `stage`, `state`, `staIp`, `remainingSec`, `reason`) — **zero passwords or tokens leaked** |
| `/api/prov/scan` | `POST` | Session Token | Triggers rate-limited async scan (`>= 10 s` interval) and returns cached SSID/RSSI/channel/security list |
| `/api/prov/connect` | `POST` | Session Token | Parses URL-encoded `token`, `ssid`, `pass`; triggers asynchronous `AP_STATION` verify-before-commit |
| `/api/prov/cancel` | `POST` | Session Token | Cancels active provisioning session and stops SoftAP/portal |
| `/api/prov/reset-net` | `POST` | Session Token + `confirm=1` | Resets **only** network configuration (preserving sensors, calibrations, history, models, and active critical safety lockouts) |
| OS Captive Checks (`/generate_204`, `/hotspot-detect.html`, `/ncsi.txt`, `/connecttest.txt`, `/fwlink`) | `GET` | Local AP | Redirects (`302 Found`) to `http://192.168.4.1/` |

Any non-allowlisted path (such as `/api/pump/start` or `/api/relay/on`) is rejected cleanly (`isAllowedEndpointPath() == false`).

---

## 3. Resource & Memory Discipline

- **Static / Stack-Bounded Buffers**: Portal HTML rendering (`renderPortalHtml`), status JSON (`renderStatusJson`), scan JSON (`renderScanJson`), and form URL decoding operate entirely on caller-provided fixed-size `char` buffers — zero `Arduino String` heap fragmentation in request handlers.
- **Immediate Cleanup**: When provisioning finishes (after the `15 s` confirmation grace window), cancels, or times out, `CaptivePortal::stop()` immediately shuts down `httpd_stop()` and `DNSServer::stop()`, freeing all socket and HTTP server RAM for normal operation (and for Phase 9's production web server).
- **Zero Password Echo**: Neither rendered HTML nor `/api/prov/status` ever echoes the SoftAP WPA2 secret or stored STA password.
