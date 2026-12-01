# TankView 2.0 — Partition Table Assessment (Phase 14)

This document summarizes the Phase 14 review of `partitions/tankview_4mb.csv` against the confirmed `4,194,304 B` (`4 MiB`) physical Flash ceiling.

1. **Current Partition Table Status**: **PRESERVED UNCHANGED** (`DEC-P14-01`). All Phases 1–14 features compile and fit within `app0` (`86.26%`), `webui` (`20.27%` including manifest), and `datafs` (bounded ring retention).
2. **Dual-OTA Readiness**: Keeping symmetrical `1,472 KiB` `app0` and `app1` slots preserves atomic rollback capability for Phase 17 OTA updates.
3. **LittleFS Path Constraint**: Staged `/www/...` paths stay strictly `<= 24` chars (well under the `31`-char SPIFFS/LittleFS limit discovered and resolved in Phase 13).
4. **Identified Surplus for Phase 15 Decision**: `webui` uses only `90.80 KiB` of `448 KiB` (`~357 KiB` unused). See `docs/flash-utilization.md` and `docs/ble-integration-readiness.md` for Phase 15 options (compile-time profiles vs approved partition reallocation vs hardware upgrade only if physical bench heap fails).
