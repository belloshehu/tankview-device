#include "HistoricalPayloads.h"

#include "BinaryCodec.h"

namespace tankview {
namespace storage {

namespace {
void putOptF32(BinaryWriter& w, const OptionalFloat& v) {
    w.putBool(v.hasValue());
    w.putF32(v.valueOr(0.0f));
}
void getOptF32(BinaryReader& r, OptionalFloat& out) {
    bool has = false;
    float f  = 0.0f;
    r.getBool(has);
    r.getF32(f);
    out = has ? OptionalFloat::some(f) : OptionalFloat::none();
}
void putOptBool(BinaryWriter& w, const OptionalBool& v) {
    w.putBool(v.hasValue());
    w.putBool(v.valueOr(false));
}
void getOptBool(BinaryReader& r, OptionalBool& out) {
    bool has = false, b = false;
    r.getBool(has);
    r.getBool(b);
    out = has ? OptionalBool::some(b) : OptionalBool::none();
}
}  // namespace

StorageResult PersistedPumpSession::encode(uint8_t* outBuf, size_t maxLen, uint16_t& outLen) const {
    outLen = 0U;
    BinaryWriter w(outBuf, maxLen);
    w.putU32(sessionId);
    w.putU32(bootId);
    w.putU32(startMonoMs);
    w.putU32(stopMonoMs);
    w.putU32(monotonicDurationSec);
    w.putBool(durationKnown);
    w.putU64(startWallEpochSec);
    w.putU64(stopWallEpochSec);
    w.putU8(static_cast<uint8_t>(timeValidity));
    w.putU8(static_cast<uint8_t>(operatingMode));
    w.putU8(commandSource);
    w.putU8(static_cast<uint8_t>(configuredPrimarySensor));
    w.putU8(static_cast<uint8_t>(activeMeasurementSource));
    putOptF32(w, startLevelPct);
    putOptF32(w, endLevelPct);
    putOptF32(w, startMinBoundPct);
    putOptF32(w, startMaxBoundPct);
    putOptF32(w, endMinBoundPct);
    putOptF32(w, endMaxBoundPct);
    putOptBool(w, startFloatActive);
    putOptBool(w, endFloatActive);
    w.putU32(configRevision);
    w.putU32(calibrationRevision);
    w.putU8(static_cast<uint8_t>(startReason));
    w.putU8(static_cast<uint8_t>(stopReason));
    putOptF32(w, estimatedVolumeDeltaLiters);
    w.putU8(static_cast<uint8_t>(sensorHealthStart));
    w.putU8(static_cast<uint8_t>(sensorHealthStop));
    w.putU8(safetyEventCount);
    w.putBool(physicalOperationVerified);
    w.putBool(normalCompletion);
    w.putBool(interrupted);
    w.putU8(static_cast<uint8_t>(dataQuality));
    w.putBool(timingLearningEligible);
    w.putBool(volumetricLearningEligible);

    if (!w.ok()) {
        return StorageResult::INVALID_DATA;
    }
    outLen = static_cast<uint16_t>(w.size());
    return StorageResult::SUCCESS;
}

StorageResult PersistedPumpSession::decode(const uint8_t* buf, size_t len,
                                           PersistedPumpSession& out) {
    BinaryReader r(buf, len);
    PersistedPumpSession s{};
    uint8_t tv = 0U, om = 0U, ps = 0U, as = 0U, sr = 0U, st = 0U, hs = 0U, he = 0U, dq = 0U;
    r.getU32(s.sessionId);
    r.getU32(s.bootId);
    r.getU32(s.startMonoMs);
    r.getU32(s.stopMonoMs);
    r.getU32(s.monotonicDurationSec);
    r.getBool(s.durationKnown);
    r.getU64(s.startWallEpochSec);
    r.getU64(s.stopWallEpochSec);
    r.getU8(tv);
    r.getU8(om);
    r.getU8(s.commandSource);
    r.getU8(ps);
    r.getU8(as);
    getOptF32(r, s.startLevelPct);
    getOptF32(r, s.endLevelPct);
    getOptF32(r, s.startMinBoundPct);
    getOptF32(r, s.startMaxBoundPct);
    getOptF32(r, s.endMinBoundPct);
    getOptF32(r, s.endMaxBoundPct);
    getOptBool(r, s.startFloatActive);
    getOptBool(r, s.endFloatActive);
    r.getU32(s.configRevision);
    r.getU32(s.calibrationRevision);
    r.getU8(sr);
    r.getU8(st);
    getOptF32(r, s.estimatedVolumeDeltaLiters);
    r.getU8(hs);
    r.getU8(he);
    r.getU8(s.safetyEventCount);
    r.getBool(s.physicalOperationVerified);
    r.getBool(s.normalCompletion);
    r.getBool(s.interrupted);
    r.getU8(dq);
    r.getBool(s.timingLearningEligible);
    r.getBool(s.volumetricLearningEligible);

    if (!r.ok()) {
        return StorageResult::CORRUPTED_RECORD;
    }
    s.timeValidity            = static_cast<timesvc::TimeValidity>(tv);
    s.operatingMode           = static_cast<pump::PumpMode>(om);
    s.configuredPrimarySensor = static_cast<sensors::SensorType>(ps);
    s.activeMeasurementSource = static_cast<sensors::SensorType>(as);
    s.startReason             = static_cast<pump::PumpTransitionReason>(sr);
    s.stopReason              = static_cast<pump::PumpStopReason>(st);
    s.sensorHealthStart       = static_cast<sensors::SensorHealthState>(hs);
    s.sensorHealthStop        = static_cast<sensors::SensorHealthState>(he);
    s.dataQuality             = static_cast<DataQuality>(dq);
    out                       = s;
    return StorageResult::SUCCESS;
}

StorageResult PersistedWaterLevelRecord::encode(uint8_t* outBuf, size_t maxLen,
                                                uint16_t& outLen) const {
    outLen = 0U;
    BinaryWriter w(outBuf, maxLen);
    w.putU8(static_cast<uint8_t>(sensorType));
    w.putF32(rawValue);
    putOptF32(w, waterDepthMeters);
    putOptF32(w, waterLevelPct);
    putOptF32(w, waterVolumeLiters);
    putOptF32(w, minBoundPct);
    putOptF32(w, maxBoundPct);
    putOptF32(w, uncertaintyPct);
    w.putU8(static_cast<uint8_t>(sensorHealth));
    w.putU32(calibrationRevision);
    w.putBool(measurementValid);
    w.putU8(static_cast<uint8_t>(measurementSource));
    w.putBool(commandedPumpOn);
    w.putU8(static_cast<uint8_t>(verifiedFeedback));
    w.putU8(static_cast<uint8_t>(trigger));
    if (!w.ok()) {
        return StorageResult::INVALID_DATA;
    }
    outLen = static_cast<uint16_t>(w.size());
    return StorageResult::SUCCESS;
}

StorageResult PersistedWaterLevelRecord::decode(const uint8_t* buf, size_t len,
                                                PersistedWaterLevelRecord& out) {
    BinaryReader r(buf, len);
    PersistedWaterLevelRecord w{};
    uint8_t st = 0U, sh = 0U, ms = 0U, fb = 0U, tr = 0U;
    r.getU8(st);
    r.getF32(w.rawValue);
    getOptF32(r, w.waterDepthMeters);
    getOptF32(r, w.waterLevelPct);
    getOptF32(r, w.waterVolumeLiters);
    getOptF32(r, w.minBoundPct);
    getOptF32(r, w.maxBoundPct);
    getOptF32(r, w.uncertaintyPct);
    r.getU8(sh);
    r.getU32(w.calibrationRevision);
    r.getBool(w.measurementValid);
    r.getU8(ms);
    r.getBool(w.commandedPumpOn);
    r.getU8(fb);
    r.getU8(tr);
    if (!r.ok()) {
        return StorageResult::CORRUPTED_RECORD;
    }
    w.sensorType        = static_cast<sensors::SensorType>(st);
    w.sensorHealth      = static_cast<sensors::SensorHealthState>(sh);
    w.measurementSource = static_cast<sensors::MeasurementSource>(ms);
    w.verifiedFeedback  = static_cast<diagnostics::PumpFeedbackState>(fb);
    w.trigger           = static_cast<WaterLevelTrigger>(tr);
    out                 = w;
    return StorageResult::SUCCESS;
}

StorageResult PersistedFloatTransitionRecord::encode(uint8_t* outBuf, size_t maxLen,
                                                     uint16_t& outLen) const {
    outLen = 0U;
    BinaryWriter w(outBuf, maxLen);
    w.putBool(previousState);
    w.putBool(newState);
    w.putU8(static_cast<uint8_t>(role));
    w.putU8(static_cast<uint8_t>(controlMode));
    w.putBool(detectsAtOrAbove);
    w.putBool(commandedPumpOn);
    w.putU8(static_cast<uint8_t>(sensorHealth));
    w.putBool(timeSincePrevKnown);
    w.putU32(timeSincePrevSec);
    putOptF32(w, knownHeightMeters);
    putOptF32(w, knownVolumeLiters);
    w.putBool(measurementValid);
    w.putU8(static_cast<uint8_t>(observationKind));
    if (!w.ok()) {
        return StorageResult::INVALID_DATA;
    }
    outLen = static_cast<uint16_t>(w.size());
    return StorageResult::SUCCESS;
}

StorageResult PersistedFloatTransitionRecord::decode(const uint8_t* buf, size_t len,
                                                     PersistedFloatTransitionRecord& out) {
    BinaryReader r(buf, len);
    PersistedFloatTransitionRecord f{};
    uint8_t ro = 0U, cm = 0U, sh = 0U, ok = 0U;
    r.getBool(f.previousState);
    r.getBool(f.newState);
    r.getU8(ro);
    r.getU8(cm);
    r.getBool(f.detectsAtOrAbove);
    r.getBool(f.commandedPumpOn);
    r.getU8(sh);
    r.getBool(f.timeSincePrevKnown);
    r.getU32(f.timeSincePrevSec);
    getOptF32(r, f.knownHeightMeters);
    getOptF32(r, f.knownVolumeLiters);
    r.getBool(f.measurementValid);
    r.getU8(ok);
    if (!r.ok()) {
        return StorageResult::CORRUPTED_RECORD;
    }
    f.role            = static_cast<sensors::FloatSwitchRole>(ro);
    f.controlMode     = static_cast<sensors::FloatControlMode>(cm);
    f.sensorHealth    = static_cast<sensors::SensorHealthState>(sh);
    f.observationKind = static_cast<FloatObservationKind>(ok);
    out               = f;
    return StorageResult::SUCCESS;
}

StorageResult PersistedConsumptionObservation::encode(uint8_t* outBuf, size_t maxLen,
                                                      uint16_t& outLen) const {
    outLen = 0U;
    BinaryWriter w(outBuf, maxLen);
    w.putU8(static_cast<uint8_t>(sensorType));
    w.putU32(startMonoMs);
    w.putU32(endMonoMs);
    w.putU32(observationDurationSec);
    putOptF32(w, startLevelPct);
    putOptF32(w, endLevelPct);
    putOptF32(w, startVolumeLiters);
    putOptF32(w, endVolumeLiters);
    putOptF32(w, observedNetVolumeReductionLiters);
    putOptF32(w, uncertaintyPct);
    w.putU8(static_cast<uint8_t>(sensorHealth));
    w.putU8(static_cast<uint8_t>(pumpFeedback));
    w.putBool(floatIntervalOnly);
    if (!w.ok()) {
        return StorageResult::INVALID_DATA;
    }
    outLen = static_cast<uint16_t>(w.size());
    return StorageResult::SUCCESS;
}

StorageResult PersistedConsumptionObservation::decode(const uint8_t* buf, size_t len,
                                                      PersistedConsumptionObservation& out) {
    BinaryReader r(buf, len);
    PersistedConsumptionObservation o{};
    uint8_t st = 0U, sh = 0U, fb = 0U;
    r.getU8(st);
    r.getU32(o.startMonoMs);
    r.getU32(o.endMonoMs);
    r.getU32(o.observationDurationSec);
    getOptF32(r, o.startLevelPct);
    getOptF32(r, o.endLevelPct);
    getOptF32(r, o.startVolumeLiters);
    getOptF32(r, o.endVolumeLiters);
    getOptF32(r, o.observedNetVolumeReductionLiters);
    getOptF32(r, o.uncertaintyPct);
    r.getU8(sh);
    r.getU8(fb);
    r.getBool(o.floatIntervalOnly);
    if (!r.ok()) {
        return StorageResult::CORRUPTED_RECORD;
    }
    o.sensorType   = static_cast<sensors::SensorType>(st);
    o.sensorHealth = static_cast<sensors::SensorHealthState>(sh);
    o.pumpFeedback = static_cast<diagnostics::PumpFeedbackState>(fb);
    out            = o;
    return StorageResult::SUCCESS;
}

StorageResult PersistedFaultRecord::encode(uint8_t* outBuf, size_t maxLen, uint16_t& outLen) const {
    outLen = 0U;
    BinaryWriter w(outBuf, maxLen);
    w.putU32(faultId);
    w.putU16(static_cast<uint16_t>(code));
    w.putU8(static_cast<uint8_t>(category));
    w.putU8(static_cast<uint8_t>(severity));
    w.putU8(static_cast<uint8_t>(confidence));
    w.putU32(firstOccurrenceMs);
    w.putU32(lastOccurrenceMs);
    w.putU32(occurrenceCount);
    w.putF32(evidenceValue);
    w.putBool(acknowledged);
    w.putBool(recoveryEligible);
    w.putU32(relatedSessionId);
    w.putU16(responseMask);
    if (!w.ok()) {
        return StorageResult::INVALID_DATA;
    }
    outLen = static_cast<uint16_t>(w.size());
    return StorageResult::SUCCESS;
}

StorageResult PersistedFaultRecord::decode(const uint8_t* buf, size_t len,
                                           PersistedFaultRecord& out) {
    BinaryReader r(buf, len);
    PersistedFaultRecord f{};
    uint16_t fc = 0U;
    uint8_t cat = 0U, sev = 0U, conf = 0U;
    r.getU32(f.faultId);
    r.getU16(fc);
    r.getU8(cat);
    r.getU8(sev);
    r.getU8(conf);
    r.getU32(f.firstOccurrenceMs);
    r.getU32(f.lastOccurrenceMs);
    r.getU32(f.occurrenceCount);
    r.getF32(f.evidenceValue);
    r.getBool(f.acknowledged);
    r.getBool(f.recoveryEligible);
    r.getU32(f.relatedSessionId);
    r.getU16(f.responseMask);
    if (!r.ok()) {
        return StorageResult::CORRUPTED_RECORD;
    }
    f.code       = static_cast<fault::FaultCode>(fc);
    f.category   = static_cast<fault::FaultCategory>(cat);
    f.severity   = static_cast<fault::FaultSeverity>(sev);
    f.confidence = static_cast<fault::FaultConfidence>(conf);
    out          = f;
    return StorageResult::SUCCESS;
}

}  // namespace storage
}  // namespace tankview
