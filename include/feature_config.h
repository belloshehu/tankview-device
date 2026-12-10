#ifndef TANKVIEW_FEATURE_CONFIG_H
#define TANKVIEW_FEATURE_CONFIG_H

// ============================================================================
// TankView 2.0 — Centralized Compile-Time Firmware Feature Configuration
//
// Confirmed ESP32 Hardware Constraints (Phase 14+ / DEC-P15-01 Option A):
//   - Physical Flash: 4,194,304 B (4 MiB) — app0/app1 OTA slots = 1,664 KiB each
//   - PSRAM: 0 B (strictly NO PSRAM-dependent features or libraries)
//
// Compile-time flags genuinely exclude optional feature code paths, RAM structs,
// and verbose debug logging from production binaries (Phase 18).
// Mandatory safety, sensor acquisition, and pump control can NEVER be disabled.
// ============================================================================

#ifndef TANKVIEW_PROD_BUILD
#define TANKVIEW_PROD_BUILD 0
#endif

#ifndef TANKVIEW_STAGING_BUILD
#define TANKVIEW_STAGING_BUILD 0
#endif

// Production log level: 0=OFF, 1=ERROR, 2=WARN, 3=INFO, 4=DEBUG
#ifndef TANKVIEW_LOG_LEVEL
#if TANKVIEW_PROD_BUILD
#define TANKVIEW_LOG_LEVEL 2
#else
#define TANKVIEW_LOG_LEVEL 4
#endif
#endif

// Implemented optional features
#ifndef ENABLE_WEB_SERVER
#define ENABLE_WEB_SERVER 1
#endif

// Strictly read-only lightweight web monitoring interface in production builds:
// serves ONLY GET / (vanilla animated monitor) and GET /api/v1/public/status.
// Configuration, pump control, calibration, and admin management move to BLE & GLCD.
#ifndef ENABLE_WEB_READONLY_MONITOR
#if TANKVIEW_PROD_BUILD
#define ENABLE_WEB_READONLY_MONITOR 1
#else
#define ENABLE_WEB_READONLY_MONITOR 0
#endif
#endif

#ifndef ENABLE_WEBSOCKET
#if ENABLE_WEB_READONLY_MONITOR
#define ENABLE_WEBSOCKET 0
#else
#define ENABLE_WEBSOCKET 1
#endif
#endif

// Heavy analytics, bulk CSV/JSON export, extended maintenance baselines & dev mocks
// default to OFF in production profiles (moved to mobile app / future cloud).
#ifndef ENABLE_HISTORICAL_ANALYTICS
#if TANKVIEW_PROD_BUILD
#define ENABLE_HISTORICAL_ANALYTICS 0
#else
#define ENABLE_HISTORICAL_ANALYTICS 1
#endif
#endif

#ifndef ENABLE_HISTORICAL_EXPORT
#if TANKVIEW_PROD_BUILD
#define ENABLE_HISTORICAL_EXPORT 0
#else
#define ENABLE_HISTORICAL_EXPORT 1
#endif
#endif

#ifndef ENABLE_EXTENDED_DIAGNOSTICS
#if TANKVIEW_PROD_BUILD
#define ENABLE_EXTENDED_DIAGNOSTICS 0
#else
#define ENABLE_EXTENDED_DIAGNOSTICS 1
#endif
#endif

#ifndef ENABLE_DEV_SIMULATION
#if TANKVIEW_PROD_BUILD
#define ENABLE_DEV_SIMULATION 0
#else
#define ENABLE_DEV_SIMULATION 1
#endif
#endif

// Phase 18.1: Domestic single-admin authentication model (no multi-user CRUD in prod)
#ifndef ENABLE_SINGLE_ADMIN_MODE
#if TANKVIEW_PROD_BUILD
#define ENABLE_SINGLE_ADMIN_MODE 1
#else
#define ENABLE_SINGLE_ADMIN_MODE 0
#endif
#endif

#ifndef ENABLE_MULTI_USER_MANAGEMENT
#if TANKVIEW_PROD_BUILD
#define ENABLE_MULTI_USER_MANAGEMENT 0
#else
#define ENABLE_MULTI_USER_MANAGEMENT 1
#endif
#endif

// Bluetooth Low Energy (NimBLE peripheral) — 0 in esp32dev_prod_wifi, 1 in connected/dev
#ifndef ENABLE_BLE
#define ENABLE_BLE 1
#endif

// Phase 17 Signed Dual-Slot OTA Firmware Updates
#ifndef ENABLE_OTA
#define ENABLE_OTA 1
#endif

// Future Phase 19 Firebase cloud integration — MUST remain 0 during Phase 18
#ifndef ENABLE_FIREBASE
#define ENABLE_FIREBASE 0
#endif

// Compile-time dependency invariants
#if !ENABLE_WEB_SERVER && ENABLE_WEBSOCKET
#undef ENABLE_WEBSOCKET
#define ENABLE_WEBSOCKET 0
#endif

// Mandatory safety & control invariants (non-disableable)
#define TANKVIEW_MANDATORY_SAFETY_ENABLED 1
#define TANKVIEW_MANDATORY_PUMP_CONTROL_ENABLED 1
#define TANKVIEW_PSRAM_REQUIRED 0

namespace tankview {
namespace features {

struct CompileTimeFeatureMask {
    bool webServer;
    bool webReadOnlyMonitor;
    bool webSocket;
    bool historicalAnalytics;
    bool historicalExport;
    bool extendedDiagnostics;
    bool ble;
    bool firebase;
    bool ota;
};

inline CompileTimeFeatureMask getCompileTimeFeatures() {
    return CompileTimeFeatureMask{
        ENABLE_WEB_SERVER != 0,
        ENABLE_WEB_READONLY_MONITOR != 0,
        ENABLE_WEBSOCKET != 0,
        ENABLE_HISTORICAL_ANALYTICS != 0,
        ENABLE_HISTORICAL_EXPORT != 0,
        ENABLE_EXTENDED_DIAGNOSTICS != 0,
        ENABLE_BLE != 0,
        ENABLE_FIREBASE != 0,
        ENABLE_OTA != 0,
    };
}

}  // namespace features
}  // namespace tankview

#endif  // TANKVIEW_FEATURE_CONFIG_H
