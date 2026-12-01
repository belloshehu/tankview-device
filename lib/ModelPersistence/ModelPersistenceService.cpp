#include "ModelPersistenceService.h"

#include <string.h>

#include "BinaryCodec.h"

namespace tankview {
namespace prediction {

namespace {

void writeOnlineStats(storage::BinaryWriter& w, const OnlineStatistics& st) {
    w.putU32(st.count());
    w.putF32(st.effectiveCount());
    w.putF32(st.mean());
    w.putF32(st.getM2());
    w.putF32(st.ewma());
    w.putF32(st.minVal());
    w.putF32(st.maxVal());
    w.putU32(st.outlierCount());
    const uint8_t wn = static_cast<uint8_t>(st.windowCount());
    w.putU8(wn);
    for (uint8_t i = 0U; i < wn; ++i) {
        w.putF32(st.windowValue(i));
    }
}

bool readOnlineStats(storage::BinaryReader& r, OnlineStatistics& st) {
    uint32_t cnt = 0U, outl = 0U;
    float eff = 0.0f, meanV = 0.0f, m2 = 0.0f, ewma = 0.0f, minV = 0.0f, maxV = 0.0f;
    uint8_t wn = 0U;
    if (!r.getU32(cnt) || !r.getF32(eff) || !r.getF32(meanV) || !r.getF32(m2) ||
        !r.getF32(ewma) || !r.getF32(minV) || !r.getF32(maxV) || !r.getU32(outl) ||
        !r.getU8(wn)) {
        return false;
    }
    if (wn > app_config::PRED_ROLLING_WINDOW_SIZE) {
        return false;
    }
    float win[app_config::PRED_ROLLING_WINDOW_SIZE];
    for (uint8_t i = 0U; i < wn; ++i) {
        if (!r.getF32(win[i])) {
            return false;
        }
    }
    st.restoreState(cnt, eff, meanV, m2, ewma, minV, maxV, outl, win, wn);
    return true;
}

void writeModelMeta(storage::BinaryWriter& w, const ModelMetadata& m) {
    w.putU16(m.modelId);
    w.putU32(m.modelRevision);
    w.putU8(static_cast<uint8_t>(m.modelType));
    w.putU8(static_cast<uint8_t>(m.state));
    w.putU8(static_cast<uint8_t>(m.sensorType));
    w.putU32(m.configRevision);
    w.putU32(m.calibrationRevision);
    w.putU32(m.trainingSampleCount);
    w.putF32(m.effectiveSampleCount);
    w.putU32(m.outlierCount);
    w.putU32(m.abnormalCount);
    w.putU32(m.lastTrainingMs);
    w.putU32(m.modelAgeSec);
    w.putF32(m.normalizedMaePct);
    w.putBool(m.ready);
    w.putU8(static_cast<uint8_t>(m.invalidationReason));
}

bool readModelMeta(storage::BinaryReader& r, ModelMetadata& m) {
    uint8_t mt = 0U, st = 0U, sens = 0U, inv = 0U;
    if (!r.getU16(m.modelId) || !r.getU32(m.modelRevision) || !r.getU8(mt) || !r.getU8(st) ||
        !r.getU8(sens) || !r.getU32(m.configRevision) || !r.getU32(m.calibrationRevision) ||
        !r.getU32(m.trainingSampleCount) || !r.getF32(m.effectiveSampleCount) ||
        !r.getU32(m.outlierCount) || !r.getU32(m.abnormalCount) || !r.getU32(m.lastTrainingMs) ||
        !r.getU32(m.modelAgeSec) || !r.getF32(m.normalizedMaePct) || !r.getBool(m.ready) ||
        !r.getU8(inv)) {
        return false;
    }
    m.modelType          = static_cast<ModelType>(mt);
    m.state              = static_cast<ModelState>(st);
    m.sensorType         = static_cast<sensors::SensorType>(sens);
    m.invalidationReason = static_cast<ModelInvalidationReason>(inv);
    return true;
}

void writeErrorAcc(storage::BinaryWriter& w, const ErrorAccumulator& a) {
    w.putU32(a.evaluatedCount);
    w.putU32(a.withinIntervalCount);
    w.putF32(static_cast<float>(a.sumAbsError));
    w.putF32(static_cast<float>(a.sumSquaredError));
    w.putF32(static_cast<float>(a.sumSignedError));
    w.putF32(static_cast<float>(a.sumAbsActual));
}

bool readErrorAcc(storage::BinaryReader& r, ErrorAccumulator& a) {
    float sa = 0.0f, ss = 0.0f, sg = 0.0f, act = 0.0f;
    if (!r.getU32(a.evaluatedCount) || !r.getU32(a.withinIntervalCount) || !r.getF32(sa) ||
        !r.getF32(ss) || !r.getF32(sg) || !r.getF32(act)) {
        return false;
    }
    a.sumAbsError     = sa;
    a.sumSquaredError = ss;
    a.sumSignedError  = sg;
    a.sumAbsActual    = act;
    return true;
}

}  // namespace

ModelPersistenceService::ModelPersistenceService(storage::IFileSystem& fs,
                                                 storage::IKeyValueStore* kv)
    : fs_(fs), kv_(kv), lastSequence_(0U), saveCount_(0U) {}

storage::StorageResult ModelPersistenceService::encodeBundle(const ModelBundleState& st,
                                                             uint32_t bundleSeq, uint8_t* buf,
                                                             size_t maxLen, size_t& outLen) {
    if (buf == nullptr || maxLen < 64U) {
        return storage::StorageResult::INVALID_DATA;
    }
    storage::BinaryWriter w(buf, maxLen - 4U);  // Reserve 4 bytes for trailing CRC32
    w.putU32(kMagic);
    w.putU16(kSchemaVersion);
    w.putU32(bundleSeq);
    w.putU32(st.savedBootId);
    w.putU32(st.configRevision);
    w.putU32(st.calibrationRevision);
    w.putU8(static_cast<uint8_t>(st.sensorType));
    w.putU8(static_cast<uint8_t>(st.floatMode));
    w.putBool(st.hasFloatSpanVol);
    w.putF32(st.floatSpanLiters);

    writeModelMeta(w, st.durationMeta);
    writeOnlineStats(w, st.durationGlobal);
    for (size_t i = 0U; i < FillingDurationModel::kMaxGroups; ++i) {
        writeOnlineStats(w, st.durationGroups[i]);
    }

    writeModelMeta(w, st.rateMeta);
    writeOnlineStats(w, st.rateNom);
    writeOnlineStats(w, st.rateLow);
    writeOnlineStats(w, st.rateHigh);

    writeModelMeta(w, st.floatMeta);
    writeOnlineStats(w, st.floatFill);
    writeOnlineStats(w, st.floatDepl);

    writeModelMeta(w, st.consMeta);
    writeOnlineStats(w, st.consLph);
    writeOnlineStats(w, st.consPct);
    for (size_t d = 0U; d < ConsumptionModel::kDayTypes; ++d) {
        for (size_t h = 0U; h < ConsumptionModel::kHoursPerDay; ++h) {
            const TimeBucketSummary& b = st.consBuckets[d][h];
            w.putU16(b.sampleCount);
            if (b.sampleCount > 0U) {
                w.putF32(b.ewmaLitersPerHour);
                w.putF32(b.meanLitersPerHour);
                w.putF32(b.m2);
            }
        }
    }

    writeErrorAcc(w, st.durErr);
    writeErrorAcc(w, st.lvlErr);
    writeErrorAcc(w, st.volErr);

    if (!w.ok()) {
        return storage::StorageResult::INVALID_DATA;
    }

    const size_t bodyLen = w.size();
    const uint32_t crc   = storage::crc32Bytes(buf, bodyLen);
    storage::BinaryWriter crcW(buf + bodyLen, 4U);
    crcW.putU32(crc);
    outLen = bodyLen + 4U;
    return storage::StorageResult::SUCCESS;
}

storage::StorageResult ModelPersistenceService::decodeBundle(const uint8_t* buf, size_t len,
                                                             ModelBundleState& out) {
    if (buf == nullptr || len < 32U) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    const size_t bodyLen = len - 4U;
    const uint32_t calcCrc = storage::crc32Bytes(buf, bodyLen);
    storage::BinaryReader crcR(buf + bodyLen, 4U);
    uint32_t storedCrc = 0U;
    if (!crcR.getU32(storedCrc) || storedCrc != calcCrc) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }

    storage::BinaryReader r(buf, bodyLen);
    uint32_t magic = 0U;
    uint16_t schema = 0U;
    if (!r.getU32(magic) || magic != kMagic) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    if (!r.getU16(schema)) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    if (schema != kSchemaVersion) {
        return storage::StorageResult::UNSUPPORTED_SCHEMA;
    }

    uint8_t sens = 0U, fm = 0U;
    if (!r.getU32(out.bundleSequence) || !r.getU32(out.savedBootId) ||
        !r.getU32(out.configRevision) || !r.getU32(out.calibrationRevision) || !r.getU8(sens) ||
        !r.getU8(fm) || !r.getBool(out.hasFloatSpanVol) || !r.getF32(out.floatSpanLiters)) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    out.sensorType = static_cast<sensors::SensorType>(sens);
    out.floatMode  = static_cast<sensors::FloatControlMode>(fm);

    if (!readModelMeta(r, out.durationMeta) || !readOnlineStats(r, out.durationGlobal)) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    for (size_t i = 0U; i < FillingDurationModel::kMaxGroups; ++i) {
        if (!readOnlineStats(r, out.durationGroups[i])) {
            return storage::StorageResult::CORRUPTED_RECORD;
        }
    }

    if (!readModelMeta(r, out.rateMeta) || !readOnlineStats(r, out.rateNom) ||
        !readOnlineStats(r, out.rateLow) || !readOnlineStats(r, out.rateHigh)) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }

    if (!readModelMeta(r, out.floatMeta) || !readOnlineStats(r, out.floatFill) ||
        !readOnlineStats(r, out.floatDepl)) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }

    if (!readModelMeta(r, out.consMeta) || !readOnlineStats(r, out.consLph) ||
        !readOnlineStats(r, out.consPct)) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    for (size_t d = 0U; d < ConsumptionModel::kDayTypes; ++d) {
        for (size_t h = 0U; h < ConsumptionModel::kHoursPerDay; ++h) {
            TimeBucketSummary& b = out.consBuckets[d][h];
            b.reset();
            if (!r.getU16(b.sampleCount)) {
                return storage::StorageResult::CORRUPTED_RECORD;
            }
            if (b.sampleCount > 0U) {
                if (!r.getF32(b.ewmaLitersPerHour) || !r.getF32(b.meanLitersPerHour) ||
                    !r.getF32(b.m2)) {
                    return storage::StorageResult::CORRUPTED_RECORD;
                }
            }
        }
    }

    if (!readErrorAcc(r, out.durErr) || !readErrorAcc(r, out.lvlErr) ||
        !readErrorAcc(r, out.volErr)) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }

    return storage::StorageResult::SUCCESS;
}

storage::StorageResult ModelPersistenceService::validateHeaderAndCrc(const uint8_t* buf, size_t len,
                                                                     uint32_t& outSeq) {
    outSeq = 0U;
    if (buf == nullptr || len < 24U) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    const uint32_t expectedCrc = storage::crc32Bytes(buf, len - 4U);
    storage::BinaryReader crcR(buf + (len - 4U), 4U);
    uint32_t storedCrc = 0U;
    if (!crcR.getU32(storedCrc) || storedCrc != expectedCrc) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    storage::BinaryReader r(buf, len - 4U);
    uint32_t magic = 0U;
    uint16_t ver   = 0U;
    if (!r.getU32(magic) || !r.getU16(ver) || magic != kMagic) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    if (ver != kSchemaVersion) {
        return storage::StorageResult::UNSUPPORTED_SCHEMA;
    }
    if (!r.getU32(outSeq)) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    return storage::StorageResult::SUCCESS;
}

storage::StorageResult ModelPersistenceService::saveBundle(const ModelBundleState& state) {
    if (!fs_.isMounted()) {
        return storage::StorageResult::NOT_INITIALIZED;
    }
    fs_.ensureDir("/models");

    const uint32_t nextSeq = lastSequence_ + 1U;
    size_t encodedLen      = 0U;
    const storage::StorageResult encSt =
        encodeBundle(state, nextSeq, ioBuf_, sizeof(ioBuf_), encodedLen);
    if (encSt != storage::StorageResult::SUCCESS) {
        return encSt;
    }

    // Alternate dual slots (odd -> A, even -> B) so active slot stays intact if power cuts mid-write
    const char* targetPath            = ((nextSeq & 1U) == 1U) ? kSlotAPath : kSlotBPath;
    const storage::StorageResult wrSt = fs_.writeFile(targetPath, ioBuf_, encodedLen);
    if (wrSt != storage::StorageResult::SUCCESS) {
        return wrSt;
    }

    lastSequence_ = nextSeq;
    ++saveCount_;

    // Persist compact 16-byte index header in NVS (optional wear-safe metadata)
    if (kv_ != nullptr && kv_->isInitialized()) {
        uint8_t metaBuf[16];
        storage::BinaryWriter mw(metaBuf, sizeof(metaBuf));
        mw.putU32(kMagic);
        mw.putU32(lastSequence_);
        mw.putU32(state.configRevision);
        mw.putU32(state.calibrationRevision);
        kv_->putBytes(kKvNamespace, kKvMetaKey, metaBuf, sizeof(metaBuf));
    }

    return storage::StorageResult::SUCCESS;
}

ModelLoadReport ModelPersistenceService::loadBundle(ModelBundleState& outState,
                                                    uint32_t expectedConfigRev,
                                                    uint32_t expectedCalRev,
                                                    sensors::SensorType expectedSensor) const {
    ModelLoadReport rep{};
    rep.status = storage::StorageResult::NOT_FOUND;

    if (!fs_.isMounted()) {
        rep.status = storage::StorageResult::NOT_INITIALIZED;
        return rep;
    }

    auto probeSlot = [&](const char* path, uint32_t& outSeq) -> storage::StorageResult {
        size_t outLen = 0U;
        const storage::StorageResult rSt = fs_.readSlice(path, 0U, ioBuf_, sizeof(ioBuf_), outLen);
        if (rSt != storage::StorageResult::SUCCESS) {
            return rSt;
        }
        return validateHeaderAndCrc(ioBuf_, outLen, outSeq);
    };

    uint32_t seqA                    = 0U;
    uint32_t seqB                    = 0U;
    const storage::StorageResult stA = probeSlot(kSlotAPath, seqA);
    const storage::StorageResult stB = probeSlot(kSlotBPath, seqB);

    const bool okA = (stA == storage::StorageResult::SUCCESS);
    const bool okB = (stB == storage::StorageResult::SUCCESS);

    if (stA == storage::StorageResult::UNSUPPORTED_SCHEMA ||
        stB == storage::StorageResult::UNSUPPORTED_SCHEMA) {
        rep.schemaMismatch = true;
    }
    if (stA == storage::StorageResult::CORRUPTED_RECORD ||
        stB == storage::StorageResult::CORRUPTED_RECORD) {
        rep.corrupted = true;
    }

    if (!okA && !okB) {
        rep.status = rep.schemaMismatch
                         ? storage::StorageResult::UNSUPPORTED_SCHEMA
                         : (rep.corrupted ? storage::StorageResult::CORRUPTED_RECORD
                                          : storage::StorageResult::NOT_FOUND);
        return rep;
    }

    const char* chosenPath = nullptr;
    if (okA && okB) {
        chosenPath = (seqA >= seqB) ? kSlotAPath : kSlotBPath;
    } else if (okA) {
        chosenPath = kSlotAPath;
        if (stB == storage::StorageResult::CORRUPTED_RECORD) {
            rep.recoveredFromBackupSlot = true;
        }
    } else {
        chosenPath = kSlotBPath;
        if (stA == storage::StorageResult::CORRUPTED_RECORD) {
            rep.recoveredFromBackupSlot = true;
        }
    }

    // Decode winning slot directly into outState (zero permanent scratchA_/scratchB_ RAM!)
    size_t outLen = 0U;
    memset(&outState, 0, sizeof(outState));
    const storage::StorageResult rdChosen =
        fs_.readSlice(chosenPath, 0U, ioBuf_, sizeof(ioBuf_), outLen);
    if (rdChosen != storage::StorageResult::SUCCESS ||
        decodeBundle(ioBuf_, outLen, outState) != storage::StorageResult::SUCCESS) {
        rep.corrupted = true;
        rep.status    = storage::StorageResult::CORRUPTED_RECORD;
        return rep;
    }

    // Validate configuration, sensor, and calibration compatibility
    const bool sensorMismatch = (expectedSensor != sensors::SensorType::NONE &&
                                 outState.sensorType != expectedSensor);
    const bool cfgMismatch    = (expectedConfigRev != 0U && outState.configRevision != 0U &&
                                 outState.configRevision != expectedConfigRev);
    const bool calMismatch    = (expectedCalRev != 0U && outState.calibrationRevision != 0U &&
                                 outState.calibrationRevision != expectedCalRev);

    if (sensorMismatch || cfgMismatch || calMismatch) {
        rep.incompatibleConfig = true;
        rep.status             = storage::StorageResult::INVALID_DATA;
        return rep;
    }

    rep.loaded         = true;
    rep.loadedSequence = outState.bundleSequence;
    rep.status         = storage::StorageResult::SUCCESS;
    return rep;
}

storage::StorageResult ModelPersistenceService::eraseAll() {
    if (fs_.isMounted()) {
        fs_.removeFile(kSlotAPath);
        fs_.removeFile(kSlotBPath);
    }
    if (kv_ != nullptr && kv_->isInitialized()) {
        kv_->removeKey(kKvNamespace, kKvMetaKey);
    }
    lastSequence_ = 0U;
    return storage::StorageResult::SUCCESS;
}

}  // namespace prediction
}  // namespace tankview
