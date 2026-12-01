# TankView 2.0 — Frontend Build & LittleFS Deployment Pipeline

**Script:** [scripts/build_dashboard.mjs](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/scripts/build_dashboard.mjs)  
**Staging Target:** `data/www/` (maps exclusively to the `448 KiB` `webui` LittleFS partition in [partitions/tankview_4mb.csv](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/partitions/tankview_4mb.csv))

---

## 1. Production Build & LittleFS Packaging Pipeline

```mermaid
flowchart LR
    Src["dashboard/src\n(Preact + TS + Tailwind v4)"] --> TSC["tsc --noEmit\nStrict Typecheck"]
    TSC --> Vite["VITE_MOCK_MODE=false vite build\nstripDevMocksPlugin + esbuild minify"]
    Vite --> Audit["Offline & Security Audit\n0 CDNs · 0 mock files · 0 dev secrets"]
    Audit --> Gzip["zlib level-9 gzip\n.html.gz · .js.gz · .css.gz"]
    Gzip --> Stage["Stage into data/www/\n+ asset-manifest.json (SHA-256)"]
    Stage --> Budget{"Staged Size <= 320 KiB\n(webui partition 448 KiB)?"}
    Budget -->|No| Fail["Abort Build (Exit 1)"]
    Budget -->|Yes| BuildFS["pio run -t buildfs -e esp32dev\n(Image Verification Only; Never Auto-Flash)"]
```

---

## 2. LittleFS Web Asset Serving & Compression Flow

```mermaid
sequenceDiagram
    autonumber
    participant Browser
    participant Transport as Esp32HttpServerTransport<br/>(Core 0)
    participant Static as StaticFileServer
    participant FS as LittleFS webui Partition

    Browser->>Transport: GET /assets/index-BMk4zeV7.js (Accept-Encoding: gzip)
    Transport->>Static: resolve(uri, gzipOk=true)
    Static->>Static: Reject "..", "//", "%2e", "/data", "/models", "/nvs"
    Static->>FS: Check /www/assets/index-BMk4zeV7.js.gz
    FS-->>Static: Found (37,528 B)
    Static-->>Transport: StaticFileDescriptor {isGzipped=true, mime=application/javascript, cache=max-age=86400}
    Transport-->>Browser: Stream 1 KiB chunks + Content-Encoding: gzip + X-Content-Type-Options: nosniff
    Note over Transport,Browser: For text/html, Transport also emits strict Content-Security-Policy, X-Frame-Options: DENY, Referrer-Policy: no-referrer
```

---

## 3. Partition Isolation Guarantee (`DEC-FE-04`)

| Partition | Offset | Size | Purpose | Touched by `build_dashboard.mjs` / `buildfs`? |
|---|---|---|---|---|
| `nvs` | `0x009000` | `32 KiB` | Device identity, Wi-Fi credentials, PBKDF2 user hashes | **NEVER** |
| `app0` / `app1` | `0x020000` / `0x190000` | `1,472 KiB` each | Firmware OTA slots | **NEVER** |
| `webui` | `0x300000` | `448 KiB` | Pre-compressed static dashboard assets (`/www/*`) | **YES (Isolated)** |
| `datafs` | `0x370000` | `512 KiB` | Historical logs, calibrations, learned prediction models | **NEVER** |

Updating or rebuilding the web dashboard filesystem image **never** erases historical pumping records, tank calibrations, predictive models, Wi-Fi configuration, or local user credentials.


> [!WARNING]
> **Critical PlatformIO `buildfs`/`uploadfs` Multi-SPIFFS Partition Discovery (Verified Phase 11)**:
> Because [partitions/tankview_4mb.csv](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/partitions/tankview_4mb.csv) defines two `data, spiffs` partitions (`webui` `0x70000` @ `0x300000` followed by `datafs` `0x80000` @ `0x370000`), PlatformIO's default `pio run -t buildfs` selects the **last** matching `spiffs` entry and emits a `524,288 B` (`512 KiB`) image sized for `datafs`.
> **Do NOT run `pio run -t uploadfs` directly against physical hardware until a `webui`-targeted flash offset (`0x300000`, size `0x70000`) is configured via an approved PlatformIO extra script or explicit `mklittlefs -s 0x70000` + `esptool.py write_flash 0x300000` workflow in Phase 18.**
