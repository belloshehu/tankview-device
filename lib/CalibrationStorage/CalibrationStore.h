#ifndef TANKVIEW_CALIBRATION_STORE_H
#define TANKVIEW_CALIBRATION_STORE_H

#include <stdint.h>

#include "IKeyValueStore.h"
#include "PressureCalibration.h"
#include "ReedCalibration.h"
#include "SensorConfiguration.h"
#include "StorageResult.h"
#include "optional_value.h"

namespace tankview {
namespace calibration {

// Independent persistent Float Switch calibration & installation record (Phase 6 Section 7).
struct FloatCalibrationRecord {
    uint32_t                   calibrationRevision;
    bool                       activeHigh;
    bool                       normallyOpen;
    bool                       detectsAtOrAbove;
    bool                       activeMeansFillDemand;
    sensors::FloatSwitchRole   role;
    sensors::FloatControlMode  controlMode;
    uint32_t                   debounceMs;
    bool                       mechanicallySeparatedPositions;
    OptionalFloat              knownUpperHeightMeters;
    OptionalFloat              knownLowerHeightMeters;
    OptionalFloat              knownUpperVolumeLiters;
    OptionalFloat              knownLowerVolumeLiters;
    bool                       installationVerified;

    static FloatCalibrationRecord createDefault();
};

struct ReedCalibrationRecord {
    uint32_t             calibrationRevision;
    ReedCalibrationTable table;

    static ReedCalibrationRecord createDefault();
};

struct PressureCalibrationRecord {
    uint32_t                calibrationRevision;
    PressureCalibrationData data;

    static PressureCalibrationRecord createDefault();
};

// Independent per-sensor calibration store backed by portable little-endian binary encoding + CRC32.
// Changing primary sensors NEVER deletes calibrations belonging to other sensors.
// Updating a calibration increments its independent calibrationRevision to segment learning history.
class CalibrationStore {
public:
    static constexpr const char* kKvNamespace = "tv_cal";
    static constexpr const char* kKeyFloat    = "cal_flt_v1";
    static constexpr const char* kKeyReed     = "cal_red_v1";
    static constexpr const char* kKeyPressure = "cal_prs_v1";

    explicit CalibrationStore(storage::IKeyValueStore& kv);

    storage::StorageResult loadFloat(FloatCalibrationRecord& outRec);
    storage::StorageResult saveFloat(FloatCalibrationRecord& rec);

    storage::StorageResult loadReed(ReedCalibrationRecord& outRec);
    storage::StorageResult saveReed(ReedCalibrationRecord& rec);

    storage::StorageResult loadPressure(PressureCalibrationRecord& outRec);
    storage::StorageResult savePressure(PressureCalibrationRecord& rec);

    storage::StorageResult clearSensor(sensors::SensorType sensorType);
    storage::StorageResult clearAll();

private:
    storage::IKeyValueStore& kv_;
};

}  // namespace calibration
}  // namespace tankview

#endif  // TANKVIEW_CALIBRATION_STORE_H
