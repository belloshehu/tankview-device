# TankView 2.0 Static File Serving (`webui` Partition)

## 1. Partition Isolation
- Web UI static assets live exclusively in the dedicated `webui` LittleFS partition mounted read-only at `/webui` (`app_config::STORAGE_WEBUI_MOUNT_POINT`), completely isolated from operational historical data and learned models in `datafs` (`/data`).
- `gWebUiFs.mount()` NEVER auto-formats the partition on mount failure.
- Minimal Phase 9 diagnostic placeholder asset: `data/www/index.html` (full Preact dashboard arrives in Phase 11).

## 2. Path Traversal & Security Hardening
`StaticFileServer` (`lib/WebServer/StaticFileServer.h`):
- Rejects any URI containing `..`, `\`, control characters, or null bytes (`403 FORBIDDEN_PATH`).
- Rejects any URI targeting `/api/*` or `/ws/*` so API paths never fall through to filesystem lookups.
- Maps `/` to `/www/index.html` and supports transparent `.gz` pre-compressed asset resolution when `Accept-Encoding: gzip` is present.
- Streams files in fixed `512 B` static chunks (`Esp32HttpServerTransport::staticChunkBuf_`) to keep DRAM and stack usage flat regardless of asset size.
- Sets `X-Content-Type-Options: nosniff` and appropriate `Cache-Control` headers (`no-cache` for HTML, immutable cache for fingerprinted assets).
