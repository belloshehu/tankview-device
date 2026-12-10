# TankView 2.0 — Scoped Factory Reset Specification

## 1. Unified Reset Scopes (`FactoryResetManager`)
Implemented in `lib/SystemRecovery/FactoryResetManager.{h,cpp}` and exposed via `POST /api/v1/system/factory-reset` (`PERM_FACTORY_RESET` + CSRF + TLS) and GLCD `MenuManager`:

| Scope | Erased Domains | Preserved Domains | Physical Confirmation |
|---|---|---|---|
| `NETWORK_ONLY` | `tv_net/{net_a,net_b}`, custom hostname | `tv_net/ap_sec`, auth, sensors, calibrations, history, `tv_mfg`, lockouts | Admin auth |
| `CONFIG_ONLY` | `tv_cfg/*`, `tankview_cfg/sys_cfg_v1` (restores `FLOAT_SWITCH` + `PumpMode::OFF`) | Wi-Fi, auth, history, `tv_mfg`, lockouts | Admin auth |
| `HISTORICAL_DATA` | `datafs` history segments, `tv_stat`, learned models | Wi-Fi, auth, config, calibrations, `tv_mfg`, lockouts | Admin auth |
| `AUTH_RECOVERY` | `tv_auth/{auth_a,auth_b,auth_init}`, all active sessions | Wi-Fi, config, calibrations, history, `tv_mfg`, lockouts | **Required** (`PHYS_OP_PASSWORD_RECOVERY`) |
| `OWNERSHIP_RESET` | Sessions, BLE bonds, Wi-Fi STA, rotates `ap_sec`, `tv_tls`, `tv_meta/sync_seq`, cloud claim epoch | `tv_mfg`, active lockouts | **Required** (`PHYS_OP_OWNERSHIP_TRANSFER`) |
| `FULL_FACTORY_RESET` | Auth, sessions, BLE bonds, Wi-Fi + rotates `ap_sec`, `tv_tls`, config, calibrations, history, stats, models, maintenance (`FLOAT_SWITCH` + `PumpMode::OFF`) | **Immutable `tv_mfg` manufacturing identity** & **active critical safety lockouts (`tv_saf`)** | **Required** (`PHYS_OP_FACTORY_RESET` or deliberate GLCD confirmation) |

## 2. Safety Guarantees
- Pump relay must be safely OFF (`PumpController::enterMaintenanceInhibit`) before config, ownership, or full factory reset executes.
- Active critical safety lockouts are **never** silently cleared by any reset scope.
- Every reset attempt (allowed or denied) is recorded in `SecurityAuditService` (`AUDIT_FACTORY_RESET`).
