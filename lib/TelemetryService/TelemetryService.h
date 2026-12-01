#ifndef TANKVIEW_TELEMETRY_SERVICE_H
#define TANKVIEW_TELEMETRY_SERVICE_H

#include <stddef.h>
#include <stdint.h>

#include "DeviceIdentity.h"
#include "HalInterfaces.h"
#include "InterCoreCommunication.h"
#include "PredictionTelemetry.h"
#include "PumpTelemetry.h"
#include "SafetyTelemetry.h"
#include "SensorTypes.h"
#include "StorageTelemetry.h"
#include "TaskDiagnostics.h"
#include "TimeService.h"
#include "WiFiTypes.h"
#include "app_config.h"

namespace tankview {
namespace telemetry {

// Unified thread-safe aggregated telemetry snapshot for REST & WebSocket consumers (Phase 9 Sec 26).
// Built strictly from copy-only InterCoreHub snapshots — never accesses mutable Core 1 objects!
struct AggregatedTelemetrySnapshot {
    uint32_t                            snapshotRevision;
    uint32_t                            bootId;
    uint32_t                            configRevision;
    uint32_t                            calibrationRevision;
    hal::TimeMs                         uptimeMs;
    timesvc::TimeValidity               timeValidity;
    uint64_t                            wallClockEpochSec;  // 0 when UNSYNCHRONIZED
    int16_t                             timezoneOffsetMinutes;
    uint32_t                            measurementAgeMs;

    char                                deviceId[16];
    char                                deviceName[33];
    char                                hostname[33];

    bool                                hasControl;
    tasks::ControlStateSnapshot         control;
    bool                                hasPrediction;
    prediction::PredictionTelemetrySnapshot prediction;
    bool                                hasStorage;
    storage::StorageTelemetrySnapshot   storage;
    bool                                hasNetwork;
    network::NetworkTelemetrySnapshot   network;
    bool                                hasMulticore;
    tasks::MulticoreDiagnosticsSnapshot multicore;
};

struct TelemetryScheduleConfig {
    uint32_t levelIntervalMs;
    uint32_t pumpIntervalMs;
    uint32_t sensorHealthIntervalMs;
    uint32_t predictionIntervalMs;
    uint32_t networkIntervalMs;
    uint32_t diagnosticsIntervalMs;

    static TelemetryScheduleConfig createDefault() {
        TelemetryScheduleConfig c{};
        c.levelIntervalMs        = app_config::TELE_INTERVAL_LEVEL_MS;
        c.pumpIntervalMs         = app_config::TELE_INTERVAL_PUMP_MS;
        c.sensorHealthIntervalMs = app_config::TELE_INTERVAL_SENSOR_HEALTH_MS;
        c.predictionIntervalMs   = app_config::TELE_INTERVAL_PREDICTION_MS;
        c.networkIntervalMs      = app_config::TELE_INTERVAL_NETWORK_MS;
        c.diagnosticsIntervalMs  = app_config::TELE_INTERVAL_DIAGNOSTICS_MS;
        return c;
    }
};

struct TelemetryPublishMask {
    bool deviceStatus;
    bool sensorMeasurement;
    bool sensorHealth;
    bool sensorSelection;
    bool pumpStatus;
    bool safetyStatus;
    bool faultActive;
    bool predictionStatus;
    bool predictionEstimate;
    bool networkStatus;
    bool storageStatus;
    bool systemHealth;
    bool configurationChanged;
};

class TelemetryService {
public:
    TelemetryService(const hal::IClock& clock, const tasks::InterCoreHub& hub,
                     const identity::DeviceIdentityService& identity,
                     const timesvc::TimeService* timeService = nullptr);

    void setSchedule(const TelemetryScheduleConfig& cfg) { schedule_ = cfg; }
    const TelemetryScheduleConfig& getSchedule() const { return schedule_; }

    // Refresh copy-only snapshot from InterCoreHub + optional multicore diagnostics.
    // Returns a bitmask of which topics are due or changed for coalesced WS publication.
    TelemetryPublishMask refresh(const tasks::MulticoreDiagnosticsSnapshot* mcDiag = nullptr);

    // Thread-safe read copy of latest aggregated snapshot
    AggregatedTelemetrySnapshot getSnapshot() const { return current_; }
    uint32_t getSnapshotRevision() const { return current_.snapshotRevision; }

private:
    const hal::IClock&                     clock_;
    const tasks::InterCoreHub&             hub_;
    const identity::DeviceIdentityService& identity_;
    const timesvc::TimeService*            timeSvc_;
    TelemetryScheduleConfig                schedule_;

    AggregatedTelemetrySnapshot            current_;
    bool                                   initialized_;

    // Last published state trackers for change detection & interval coalescing
    hal::TimeMs                            lastLevelPubMs_;
    hal::TimeMs                            lastPumpPubMs_;
    hal::TimeMs                            lastHealthPubMs_;
    hal::TimeMs                            lastPredPubMs_;
    hal::TimeMs                            lastNetPubMs_;
    hal::TimeMs                            lastDiagPubMs_;

    pump::PumpState                        prevPumpState_;
    safety::SafetyState                    prevSafetyState_;
    size_t                                 prevActiveFaultCount_;
    uint32_t                               prevConfigRev_;
    sensors::SensorType                    prevPrimarySensor_;
    sensors::SensorHealthState             prevSensorHealth_;
};

}  // namespace telemetry
}  // namespace tankview

#endif  // TANKVIEW_TELEMETRY_SERVICE_H
