#ifndef TANKVIEW_FEATURE_CONFIG_H
#define TANKVIEW_FEATURE_CONFIG_H

// ============================================================================
// TankView 2.0 — Centralized Compile-Time Firmware Feature Configuration (Phase 14)
//
// Confirmed ESP32 Hardware Constraints:
//   - Physical Flash: 4,194,304 B (4 MiB) — app0/app1 OTA slots = 1,472 KiB each
//   - PSRAM: 0 B (strictly NO PSRAM-dependent features or libraries)
//
// Compile-time flags (override via PlatformIO build_flags, e.g. -DENABLE_HISTORICAL_EXPORT=0)
// genuinely exclude optional feature code paths from the compiled firmware binary.
// Mandatory safety, sensor acquisition, and pump control can NEVER be disabled.
// ============================================================================

// Implemented optional features (enabled by default in full LOCAL_WEB firmware)
#ifndef ENABLE_WEB_SERVER
#define ENABLE_WEB_SERVER 1
#endif

#ifndef ENABLE_WEBSOCKET
#define ENABLE_WEBSOCKET 1
#endif

#ifndef ENABLE_HISTORICAL_ANALYTICS
#define ENABLE_HISTORICAL_ANALYTICS 1
#endif

#ifndef ENABLE_HISTORICAL_EXPORT
#define ENABLE_HISTORICAL_EXPORT 1
#endif

#ifndef ENABLE_EXTENDED_DIAGNOSTICS
#define ENABLE_EXTENDED_DIAGNOSTICS 1
#endif

// Phase 15 Bluetooth Low Energy (NimBLE peripheral) — overridable via -DENABLE_BLE=0
#ifndef ENABLE_BLE
#define ENABLE_BLE 1
#endif

// Future phase feature flags — MUST remain 0 until their respective phases are implemented

#ifndef ENABLE_FIREBASE
#define ENABLE_FIREBASE 0
#endif

#ifndef ENABLE_OTA
#define ENABLE_OTA 0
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
