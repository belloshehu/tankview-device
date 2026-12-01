#ifndef TANKVIEW_HISTORICAL_PAYLOADS_H
#define TANKVIEW_HISTORICAL_PAYLOADS_H

#include <stddef.h>
#include <stdint.h>

#include "DataQuality.h"
#include "FaultCode.h"
#include "FaultTypes.h"
#include "HistoricalRecord.h"
#include "PumpFeedbackInterface.h"
#include "PumpTypes.h"
#include "SensorTypes.h"
#include "StorageResult.h"
#include "TimeTypes.h"
#include "optional_value.h"

namespace tankview {
namespace storage {

enum class WaterLevelTrigger : uint8_t {
    PERIODIC = 0,
    SIGNIFICANT_CHANGE,
    PUMP_START,
    PUMP_STOP,
    SOURCE_CHANGE,
    THRESHOLD_CROSSING,
    FAULT_EVENT
};

enum class FloatObservationKind : uint8_t {
    STATE_TRANSITION = 0,
    FILL_REQUEST_RECEIVED,
    UPPER_POSITION_REACHED,
    LOWER_POSITION_REACHED,
    EXCESSIVE_SWITCHING,
    INCOMPLETE_CYCLE
};

// 1. Pumping Session Payload (Phase 6 Section 10)
struct PersistedPumpSession {
    uint32_t                   sessionId;
    uint32_t                   bootId;
    hal::TimeMs                startMonoMs;
    hal::TimeMs                stopMonoMs;
    uint32_t                   monotonicDurationSec;
    bool                       durationKnown;
    uint64_t                   startWallEpochSec;
    uint64_t                   stopWallEpochSec;
    timesvc::TimeValidity      timeValidity;

    pump::PumpMode             operatingMode;
    uint8_t                    commandSource;
    sensors::SensorType        configuredPrimarySensor;
    sensors::SensorType        activeMeasurementSource;

    OptionalFloat              startLevelPct;
    OptionalFloat              endLevelPct;
    OptionalFloat              startMinBoundPct;
    OptionalFloat              startMaxBoundPct;
    OptionalFloat              endMinBoundPct;
    OptionalFloat              endMaxBoundPct;
    OptionalBool               startFloatActive;
    OptionalBool               endFloatActive;

    uint32_t                   configRevision;
    uint32_t                   calibrationRevision;
    pump::PumpTransitionReason startReason;
    pump::PumpStopReason       stopReason;
    OptionalFloat              estimatedVolumeDeltaLiters;

    sensors::SensorHealthState sensorHealthStart;
    sensors::SensorHealthState sensorHealthStop;
    uint8_t                    safetyEventCount;
    bool                       physicalOperationVerified;
    bool                       normalCompletion;
    bool                       interrupted;
    DataQuality                dataQuality;
    bool                       timingLearningEligible;
    bool                       volumetricLearningEligible;

    StorageResult encode(uint8_t* outBuf, size_t maxLen, uint16_t& outLen) const;
    static StorageResult decode(const uint8_t* buf, size_t len, PersistedPumpSession& out);
};

// 2. Water-Level History Payload (Phase 6 Section 12)
struct PersistedWaterLevelRecord {
    sensors::SensorType            sensorType;
    float                          rawValue;
    OptionalFloat                  waterDepthMeters;
    OptionalFloat                  waterLevelPct;
    OptionalFloat                  waterVolumeLiters;
    OptionalFloat                  minBoundPct;
    OptionalFloat                  maxBoundPct;
    OptionalFloat                  uncertaintyPct;
    sensors::SensorHealthState     sensorHealth;
    uint32_t                       calibrationRevision;
    bool                           measurementValid;
    sensors::MeasurementSource     measurementSource;
    bool                           commandedPumpOn;
    diagnostics::PumpFeedbackState verifiedFeedback;
    WaterLevelTrigger              trigger;

    StorageResult encode(uint8_t* outBuf, size_t maxLen, uint16_t& outLen) const;
    static StorageResult decode(const uint8_t* buf, size_t len, PersistedWaterLevelRecord& out);
};

// 3. Float Switch Transition Payload (Phase 6 Section 13 — never invents %)
struct PersistedFloatTransitionRecord {
    bool                       previousState;
    bool                       newState;
    sensors::FloatSwitchRole   role;
    sensors::FloatControlMode  controlMode;
    bool                       detectsAtOrAbove;
    bool                       commandedPumpOn;
    sensors::SensorHealthState sensorHealth;
    bool                       timeSincePrevKnown;
    uint32_t                   timeSincePrevSec;
    OptionalFloat              knownHeightMeters;
    OptionalFloat              knownVolumeLiters;
    bool                       measurementValid;
    FloatObservationKind       observationKind;

    StorageResult encode(uint8_t* outBuf, size_t maxLen, uint16_t& outLen) const;
    static StorageResult decode(const uint8_t* buf, size_t len,
                                PersistedFloatTransitionRecord& out);
};

// 4. Water Consumption Observation Payload (Phase 6 Section 14 — pump-OFF periods)
struct PersistedConsumptionObservation {
    sensors::SensorType            sensorType;
    hal::TimeMs                    startMonoMs;
    hal::TimeMs                    endMonoMs;
    uint32_t                       observationDurationSec;
    OptionalFloat                  startLevelPct;
    OptionalFloat                  endLevelPct;
    OptionalFloat                  startVolumeLiters;
    OptionalFloat                  endVolumeLiters;
    OptionalFloat                  observedNetVolumeReductionLiters;
    OptionalFloat                  uncertaintyPct;
    sensors::SensorHealthState     sensorHealth;
    diagnostics::PumpFeedbackState pumpFeedback;
    bool                           floatIntervalOnly;

    StorageResult encode(uint8_t* outBuf, size_t maxLen, uint16_t& outLen) const;
    static StorageResult decode(const uint8_t* buf, size_t len,
                                PersistedConsumptionObservation& out);
};

// 5. Fault & Safety Event History Payload (Phase 6 Section 15)
struct PersistedFaultRecord {
    uint32_t                 faultId;
    fault::FaultCode         code;
    fault::FaultCategory     category;
    fault::FaultSeverity     severity;
    fault::FaultConfidence   confidence;
    hal::TimeMs              firstOccurrenceMs;
    hal::TimeMs              lastOccurrenceMs;
    uint32_t                 occurrenceCount;
    float                    evidenceValue;
    bool                     acknowledged;
    bool                     recoveryEligible;
    uint32_t                 relatedSessionId;
    fault::FaultResponseMask responseMask;

    StorageResult encode(uint8_t* outBuf, size_t maxLen, uint16_t& outLen) const;
    static StorageResult decode(const uint8_t* buf, size_t len, PersistedFaultRecord& out);
};

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_HISTORICAL_PAYLOADS_H
