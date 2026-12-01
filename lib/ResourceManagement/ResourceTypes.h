#ifndef TANKVIEW_RESOURCE_TYPES_H
#define TANKVIEW_RESOURCE_TYPES_H

#include <stddef.h>
#include <stdint.h>

#include "feature_config.h"

namespace tankview {
namespace resources {

enum class ResourcePressureState : uint8_t {
    PRESSURE_NORMAL = 0,
    PRESSURE_ELEVATED,
    PRESSURE_HIGH,
    PRESSURE_CRITICAL
};

inline const char* resourcePressureToStr(ResourcePressureState s) {
    switch (s) {
        case ResourcePressureState::PRESSURE_NORMAL:
            return "NORMAL";
        case ResourcePressureState::PRESSURE_ELEVATED:
            return "ELEVATED";
        case ResourcePressureState::PRESSURE_HIGH:
            return "HIGH";
        case ResourcePressureState::PRESSURE_CRITICAL:
            return "CRITICAL";
        default:
            return "UNKNOWN";
    }
}

enum class OperatingProfile : uint8_t {
    STANDALONE = 0,  // Sensors, Pump, Safety, GLCD, Local Storage & Prediction (Wi-Fi/Web disabled)
    LOCAL_WEB,       // Standalone + Wi-Fi + Embedded Web Dashboard + REST + WebSocket
    MOBILE,          // Future Phase 15 (BLE) — unavailable in Phase 14
    CONNECTED,       // Future Phase 19 (Firebase) — unavailable in Phase 14
    FULL             // Future multi-transport where measured budgets allow — unavailable in Phase 14
};

inline const char* operatingProfileToStr(OperatingProfile p) {
    switch (p) {
        case OperatingProfile::STANDALONE:
            return "STANDALONE";
        case OperatingProfile::LOCAL_WEB:
            return "LOCAL_WEB";
        case OperatingProfile::MOBILE:
            return "MOBILE";
        case OperatingProfile::CONNECTED:
            return "CONNECTED";
        case OperatingProfile::FULL:
            return "FULL";
        default:
            return "UNKNOWN";
    }
}

inline bool isOperatingProfileSupported(OperatingProfile p) {
    if (p == OperatingProfile::STANDALONE) {
        return true;
    }
    if (p == OperatingProfile::LOCAL_WEB) {
        return (ENABLE_WEB_SERVER != 0);
    }
    if (p == OperatingProfile::MOBILE) {
        return (ENABLE_BLE != 0);
    }
    return false;
}

enum class SystemReadinessState : uint8_t {
    BOOTING = 0,
    INITIALIZING,
    CONFIGURATION_REQUIRED,
    CALIBRATION_REQUIRED,
    OPERATIONAL,
    DEGRADED,
    RESOURCE_RESTRICTED,
    RECOVERY_REQUIRED,
    SAFE_MODE,
    CRITICAL_FAILURE
};

inline const char* systemReadinessToStr(SystemReadinessState s) {
    switch (s) {
        case SystemReadinessState::BOOTING:
            return "BOOTING";
        case SystemReadinessState::INITIALIZING:
            return "INITIALIZING";
        case SystemReadinessState::CONFIGURATION_REQUIRED:
            return "CONFIGURATION_REQUIRED";
        case SystemReadinessState::CALIBRATION_REQUIRED:
            return "CALIBRATION_REQUIRED";
        case SystemReadinessState::OPERATIONAL:
            return "OPERATIONAL";
        case SystemReadinessState::DEGRADED:
            return "DEGRADED";
        case SystemReadinessState::RESOURCE_RESTRICTED:
            return "RESOURCE_RESTRICTED";
        case SystemReadinessState::RECOVERY_REQUIRED:
            return "RECOVERY_REQUIRED";
        case SystemReadinessState::SAFE_MODE:
            return "SAFE_MODE";
        case SystemReadinessState::CRITICAL_FAILURE:
            return "CRITICAL_FAILURE";
        default:
            return "UNKNOWN";
    }
}

enum class ServicePriority : uint8_t {
    CRITICAL = 0,    // Sensing, PumpControl, SafetyManager, E-stop, Runtime caps
    ESSENTIAL,       // Safety metadata, Config, Buttons, GLCD, Prediction, Essential history
    NONCRITICAL      // Analytics, Export, WS telemetry, Web dashboard, Background training
};

// Provisional thresholds calibrated for 320 KB internal DRAM / 0 B PSRAM ESP32.
// Subject to hardware bench refinement in Phase 18.
struct ResourcePressureThresholds {
    uint32_t elevatedHeapBytes;      // <= 64 KiB internal free heap
    uint32_t highHeapBytes;          // <= 40 KiB internal free heap
    uint32_t criticalHeapBytes;      // <= 24 KiB internal free heap
    uint32_t elevatedBlockBytes;     // <= 28 KiB largest contiguous block
    uint32_t highBlockBytes;         // <= 16 KiB largest contiguous block
    uint32_t criticalBlockBytes;     // <= 10 KiB largest contiguous block
    uint32_t heapHysteresisBytes;    // +8 KiB headroom before stepping down pressure
    uint8_t  recoveryConfirmSamples; // Consecutive healthy samples before relaxing pressure

    static ResourcePressureThresholds createDefault() {
        return {65536UL, 40960UL, 24576UL, 28672UL, 16384UL, 10240UL, 8192UL, 3U};
    }
};

struct ResourceTelemetrySnapshot {
    ResourcePressureState pressureState;
    OperatingProfile      activeProfile;
    SystemReadinessState  readinessState;

    const char* chipModel;
    uint8_t     chipRevision;
    uint8_t     chipCores;
    uint32_t    cpuFreqMhz;
    uint32_t    physicalFlashBytes;
    uint32_t    sketchSizeBytes;
    uint32_t    appPartitionBytes;
    uint32_t    psramSizeBytes;
    uint32_t    freePsramBytes;

    uint32_t totalHeapBytes;
    uint32_t freeInternalHeapBytes;
    uint32_t minFreeHeapBytes;
    uint32_t largestFreeBlockBytes;
    uint8_t  fragmentationPct;

    uint32_t minTaskStackFreeBytes;
    uint32_t allocationFailures;
    uint32_t queueSaturationEvents;
    uint32_t restrictionEvents;
    uint32_t missedControlDeadlines;

    bool allowNewWsClients;
    bool allowHistoricalExport;
    bool allowBackgroundTraining;
    uint8_t effectiveHistoryPageLimit;
    uint8_t telemetryIntervalMultiplier;
    bool criticalControlProtected;
};

}  // namespace resources
}  // namespace tankview

#endif  // TANKVIEW_RESOURCE_TYPES_H
