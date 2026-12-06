# TankView 2.0 — Firmware Versioning Strategy

## 1. Version Fields (`include/version.h`)

| Field | Constant | Phase 17 Value | Purpose |
|---|---|---|---|
| Semantic Version | `FW_VERSION_STRING` (`MAJOR.MINOR.PATCH`) | `2.0.0-p17` (`2.0.0`) | Human-readable & API release version |
| Build Identifier | `FW_BUILD_ID` (`TANKVIEW_BUILD_ID_STR`) | `YYYYMMDDHHMM` or `TANKVIEW_BUILD_ID` | Reproducible CI/release build tracking |
| Git Commit | `FW_GIT_COMMIT` (`TANKVIEW_GIT_COMMIT_STR`) | 8-char short SHA | Traceability to source commit |
| Release Channel | `FW_RELEASE_CHANNEL` | `dev` / `hwtest` / `staging` / `prod` | Prevents `dev` images on `prod` devices |
| Hardware Compatibility | `FW_HW_REV_COMPAT` | `V2` | Prevents cross-board firmware installs |
| Security Version | `FW_SECURITY_VERSION` | `1` (monotonic `uint32_t`) | Software anti-downgrade floor (`tv_ota/min_sec`) |
| Min Bootloader Version | `FW_MIN_BOOTLOADER_VERSION` | `1` | Bootloader compatibility check |
| Config Schema Version | `FW_CONFIG_SCHEMA_VERSION` | `2` | Rollback-safe configuration migration |
| Storage Schema Version | `FW_STORAGE_SCHEMA_VERSION` | `1` | LittleFS & NVS metadata compatibility |
| REST API Version | `API_VERSION_STR` | `1` (`/api/v1`) | Dashboard & API compatibility |
| BLE Protocol Version | `FW_BLE_PROTOCOL_VERSION` | `1` | Mobile BLE framing compatibility |

## 2. Exposure Surfaces (Zero Sensitive Host Metadata)
- **GLCD**: `MenuView::FIRMWARE_STATUS` displays `Ver`, `releaseChannel`, active/target OTA slot, and update state.
- **REST API**: `GET /api/v1/device` (public discovery) and `GET /api/v1/firmware/status` (authenticated diagnostics/admin).
- **Web Dashboard**: `FirmwareSystemPage` (`#/settings/firmware`) and `OverviewPage` header.
- **BLE**: Device Info Service (`0x2A26` Firmware Revision), `MSG_DEVICE_INFO_RSP (0x10)`, and `MSG_OTA_STATUS_RSP (0x77)`.
- **Serial Diagnostics**: Startup `[BOOT]` banner emits semantic version and channel without host paths or credentials.
