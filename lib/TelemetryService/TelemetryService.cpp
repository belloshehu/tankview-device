#include "TelemetryService.h"

#include <string.h>

namespace tankview {
namespace telemetry {

TelemetryService::TelemetryService(const hal::IClock& clock, const tasks::InterCoreHub& hub,
                                   const identity::DeviceIdentityService& identity,
                                   const timesvc::TimeService* timeService)
    : clock_(clock),
      hub_(hub),
      identity_(identity),
      timeSvc_(timeService),
      schedule_(TelemetryScheduleConfig::createDefault()),
      current_{},
      initialized_(false),
      lastLevelPubMs_(0UL),
      lastPumpPubMs_(0UL),
      lastHealthPubMs_(0UL),
      lastPredPubMs_(0UL),
      lastNetPubMs_(0UL),
      lastDiagPubMs_(0UL),
      prevPumpState_(pump::PumpState::INITIALIZING),
      prevSafetyState_(safety::SafetyState::NORMAL),
      prevActiveFaultCount_(0U),
      prevConfigRev_(0UL),
      prevPrimarySensor_(sensors::SensorType::NONE),
      prevSensorHealth_(sensors::SensorHealthState::INITIALIZING) {}

TelemetryPublishMask TelemetryService::refresh(const tasks::MulticoreDiagnosticsSnapshot* mcDiag) {
    TelemetryPublishMask mask{};
    const hal::TimeMs nowMs = clock_.millis();

    current_.uptimeMs = nowMs;
    strncpy(current_.deviceId, identity_.getDeviceId(), sizeof(current_.deviceId) - 1U);
    strncpy(current_.deviceName, identity_.getInfo().deviceName, sizeof(current_.deviceName) - 1U);
    strncpy(current_.hostname, identity_.getHostname(), sizeof(current_.hostname) - 1U);

    if (timeSvc_ != nullptr) {
        current_.bootId       = timeSvc_->getBootId();
        current_.timeValidity = timeSvc_->getValidity();
        current_.wallClockEpochSec =
            timeSvc_->hasValidWallClock() ? timeSvc_->now().wallClockEpochSec : 0ULL;
        current_.timezoneOffsetMinutes = timeSvc_->getTimezoneOffsetMinutes();
    } else {
        current_.bootId            = 1UL;
        current_.timeValidity      = timesvc::TimeValidity::UNSYNCHRONIZED;
        current_.wallClockEpochSec = 0ULL;
    }

    tasks::ControlStateSnapshot cSnap{};
    if (hub_.readControlSnapshot(cSnap)) {
        current_.hasControl          = true;
        current_.control             = cSnap;
        current_.configRevision      = cSnap.configRevision;
        current_.calibrationRevision = cSnap.calibrationRevision;
        current_.measurementAgeMs =
            (nowMs >= cSnap.timestampMs) ? static_cast<uint32_t>(nowMs - cSnap.timestampMs) : 0UL;
    }

    prediction::PredictionTelemetrySnapshot pSnap{};
    if (hub_.readPredictionTelemetry(pSnap)) {
        current_.hasPrediction = true;
        current_.prediction    = pSnap;
    }

    storage::StorageTelemetrySnapshot sSnap{};
    if (hub_.readStorageTelemetry(sSnap)) {
        current_.hasStorage = true;
        current_.storage    = sSnap;
    }

    network::NetworkTelemetrySnapshot nSnap{};
    if (hub_.readNetworkTelemetry(nSnap)) {
        current_.hasNetwork = true;
        current_.network    = nSnap;
    }

    if (mcDiag != nullptr) {
        current_.hasMulticore = true;
        current_.multicore    = *mcDiag;
    }

    ++current_.snapshotRevision;

    // Immediate event-driven publication triggers (pump state transitions, fault/safety changes, config changes)
    const bool firstRun = !initialized_;
    if (current_.hasControl) {
        const pump::PumpState curPump     = current_.control.pumpTelemetry.pumpState;
        const safety::SafetyState curSafe = current_.control.safetyTelemetry.safetyState;
        const size_t curFaults            = current_.control.safetyTelemetry.activeFaultCount;
        const uint32_t curRev             = current_.control.configRevision;
        const sensors::SensorType curPri  = current_.control.pumpTelemetry.configuredPrimarySensor;
        const sensors::SensorHealthState curHlth = current_.control.pumpTelemetry.sensorHealth;

        if (firstRun || curPump != prevPumpState_) {
            mask.pumpStatus   = true;
            mask.deviceStatus = true;
            prevPumpState_    = curPump;
            lastPumpPubMs_    = nowMs;
        }
        if (firstRun || curSafe != prevSafetyState_ || curFaults != prevActiveFaultCount_) {
            mask.safetyStatus     = true;
            mask.faultActive      = true;
            mask.deviceStatus     = true;
            prevSafetyState_      = curSafe;
            prevActiveFaultCount_ = curFaults;
        }
        if (firstRun || curRev != prevConfigRev_) {
            mask.configurationChanged = !firstRun;
            prevConfigRev_            = curRev;
        }
        if (firstRun || curPri != prevPrimarySensor_) {
            mask.sensorSelection = true;
            prevPrimarySensor_   = curPri;
        }
        if (firstRun || curHlth != prevSensorHealth_) {
            mask.sensorHealth = true;
            prevSensorHealth_ = curHlth;
            lastHealthPubMs_  = nowMs;
        }
    }

    // Coalesced periodic interval triggers
    if (firstRun || (nowMs - lastLevelPubMs_) >= schedule_.levelIntervalMs) {
        mask.sensorMeasurement = current_.hasControl;
        lastLevelPubMs_        = nowMs;
    }
    if (firstRun || (nowMs - lastPumpPubMs_) >= schedule_.pumpIntervalMs) {
        if (current_.hasControl &&
            current_.control.pumpTelemetry.pumpState == pump::PumpState::RUNNING) {
            mask.pumpStatus = true;
        }
        lastPumpPubMs_ = nowMs;
    }
    if (firstRun || (nowMs - lastHealthPubMs_) >= schedule_.sensorHealthIntervalMs) {
        mask.sensorHealth = current_.hasControl;
        lastHealthPubMs_  = nowMs;
    }
    if (firstRun || (nowMs - lastPredPubMs_) >= schedule_.predictionIntervalMs) {
        mask.predictionStatus   = current_.hasPrediction;
        mask.predictionEstimate = current_.hasPrediction;
        lastPredPubMs_          = nowMs;
    }
    if (firstRun || (nowMs - lastNetPubMs_) >= schedule_.networkIntervalMs) {
        mask.networkStatus = current_.hasNetwork;
        lastNetPubMs_      = nowMs;
    }
    if (firstRun || (nowMs - lastDiagPubMs_) >= schedule_.diagnosticsIntervalMs) {
        mask.systemHealth  = true;
        mask.storageStatus = current_.hasStorage;
        mask.deviceStatus  = true;
        lastDiagPubMs_     = nowMs;
    }

    initialized_ = true;
    return mask;
}

}  // namespace telemetry
}  // namespace tankview
