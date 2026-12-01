# TankView 2.0 — Web Bundle & LittleFS Budget Analysis (Phase 13)

**Build Command:** `node scripts/build_dashboard.mjs` (`VITE_MOCK_MODE=false`)  
**Target Partition:** Isolated `webui` LittleFS partition (`448.00 KiB` = `458,752 B` @ `0x300000`)

---

## 1. Phase 11 -> Phase 12 -> Phase 13 Bundle Size Comparison

| Metric | Phase 11 Baseline | Phase 12 Baseline | Phase 13 Actual | Phase 13 Delta |
|---|---:|---:|---:|---:|
| Uncompressed Assets (`dashboard/dist/` + manifest) | `153.63 KiB` (`157,314 B`) | `197.51 KiB` (`202,249 B`) | **`282.89 KiB` (`289,675 B`)** | `+85.38 KiB` |
| Staged Level-9 Gzip (`data/www/`) | `44.05 KiB` (`45,104 B`) | `55.79 KiB` (`57,124 B`) | **`87.38 KiB` (`89,478 B`)** | **`+31.59 KiB`** |
| Core Initial Shell (`i-*.js.gz` + `*.css.gz`) | `42.20 KiB` | `53.81 KiB` | **`55.10 KiB`** (`48.56 + 6.54 KiB`) | `+1.29 KiB` (Lazy-loaded routes!) |
| Share of `webui` Partition (`448.00 KiB`) | `9.83%` | `12.45%` | **`19.5%`** | `+7.05%` |
| Headroom Remaining in `320 KiB` Hard Budget | `275.95 KiB` | `264.21 KiB` | **`232.62 KiB`** | All paths `<= 24` chars (SPIFFS 31-char safe) |

---

## 2. Per-File Staged Breakdown (`data/www/`) — Lazy-Loaded Chunks (`DEC-P13-02`)

| Staged File | Uncompressed | Gzipped (Staged) | Load Strategy |
|---|---:|---:|---|
| `/www/assets/index-*.js.gz` | `170.76 KiB` | `48.70 KiB` | Core shell + Overview |
| `/www/assets/index-*.css.gz` | `29.98 KiB` | `6.55 KiB` | Design tokens + responsive tables/tabs |
| `/www/assets/SettingsPages-*.js.gz` | `32.29 KiB` | `10.12 KiB` | Lazy chunk (`#/settings/*`) |
| `/www/assets/AnalyticsPage-*.js.gz` | `15.12 KiB` | `5.02 KiB` | Lazy chunk (`#/analytics`) |
| `/www/assets/CalibrationWizardsPage-*.js.gz` | `8.40 KiB` | `3.32 KiB` | Lazy chunk (`#/settings/calibration`) |
| `/www/assets/SafetyPage-*.js.gz` | `7.57 KiB` | `2.71 KiB` | Lazy chunk (`#/safety`) |
| `/www/assets/AnalyticsCharts-*.js.gz` | `6.95 KiB` | `2.42 KiB` | Lazy chunk (Pure SVG charts) |
| `/www/assets/PredictionsDiagnosticsPage-*.js.gz` | `6.09 KiB` | `2.22 KiB` | Lazy chunk (`#/predictions`) |
| Shared lazy service/icon chunks (`analyticsService`, `settingsService`, icons) | `5.39 KiB` | `2.25 KiB` | On-demand lazy |
| `/www/index.html.gz` + `theme-init.js.gz` + `asset-manifest.json` | `5.22 KiB` | `4.84 KiB` | Entry & manifest |
| **Total** | **`283.63 KiB`** | **`88.17 KiB`** | **`19.7%` of `webui`** |

- **Zero External Assets**: 0 external CDNs, 0 web fonts, 0 raster images/videos.
- **Zero Mock Leakage**: `stripDevMocksPlugin` eliminated all mock scenarios and `MockDevToolbar` from production chunks (`0` mock files emitted; verified by `scripts/build_dashboard.mjs`).
- **Partition Isolation Reminder**: Because `datafs` follows `webui` in `partitions/tankview_4mb.csv`, Phase 18 flashing MUST target offset `0x300000` (`0x70000`) explicitly so `datafs` historical records and learned models are never overwritten.
