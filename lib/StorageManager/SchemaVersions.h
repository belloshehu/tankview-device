#ifndef TANKVIEW_SCHEMA_VERSIONS_H
#define TANKVIEW_SCHEMA_VERSIONS_H

#include <stdint.h>

namespace tankview {
namespace storage {

// Independent schema versions across all 8 storage domains (Phase 6 Section 26).
constexpr uint16_t kSchemaDeviceConfigV1Legacy  = 1U;  // Phase 4/5 PersistedSystemConfig
constexpr uint16_t kSchemaDeviceConfigCurrent   = 2U;  // Phase 6 portable binary dual-slot config
constexpr uint16_t kSchemaCalibrationCurrent    = 1U;
constexpr uint16_t kSchemaPumpSessionCurrent    = 1U;
constexpr uint16_t kSchemaWaterLevelCurrent     = 1U;
constexpr uint16_t kSchemaFloatTransitionCurrent = 1U;
constexpr uint16_t kSchemaConsumptionObsCurrent = 1U;
constexpr uint16_t kSchemaFaultRecordCurrent    = 1U;
constexpr uint16_t kSchemaStatisticsCurrent     = 1U;
constexpr uint16_t kSchemaSafetyMetadataCurrent = 1U;

struct StorageSchemaSnapshot {
    uint16_t deviceConfig;
    uint16_t calibration;
    uint16_t pumpSession;
    uint16_t waterLevel;
    uint16_t floatTransition;
    uint16_t faultRecord;
    uint16_t statistics;
    uint16_t safetyMetadata;

    static StorageSchemaSnapshot current() {
        return {kSchemaDeviceConfigCurrent,   kSchemaCalibrationCurrent,
                kSchemaPumpSessionCurrent,    kSchemaWaterLevelCurrent,
                kSchemaFloatTransitionCurrent, kSchemaFaultRecordCurrent,
                kSchemaStatisticsCurrent,     kSchemaSafetyMetadataCurrent};
    }
};

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_SCHEMA_VERSIONS_H
