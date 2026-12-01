#include "CalibrationStore.h"

#include "BinaryCodec.h"
#include "SchemaVersions.h"

namespace tankview {
namespace calibration {

namespace {
constexpr uint32_t kCalMagic = 0x5456434CUL;  // "TVCL"
}  // namespace

FloatCalibrationRecord FloatCalibrationRecord::createDefault() {
    FloatCalibrationRecord r{};
    r.calibrationRevision            = 1U;
    r.activeHigh                     = false;
    r.normallyOpen                   = true;
    r.detectsAtOrAbove               = true;
    r.activeMeansFillDemand          = false;
    r.role                           = sensors::FloatSwitchRole::PRIMARY_THRESHOLD;
    r.controlMode                    = sensors::FloatControlMode::CABLE_HYSTERESIS;
    r.debounceMs                     = 150UL;
    r.mechanicallySeparatedPositions = true;
    r.knownUpperHeightMeters         = OptionalFloat::none();
    r.knownLowerHeightMeters         = OptionalFloat::none();
    r.knownUpperVolumeLiters         = OptionalFloat::none();
    r.knownLowerVolumeLiters         = OptionalFloat::none();
    r.installationVerified           = false;
    return r;
}

ReedCalibrationRecord ReedCalibrationRecord::createDefault() {
    ReedCalibrationRecord r{};
    r.calibrationRevision = 1U;
    r.table               = ReedCalibrationTable::createEmpty();
    return r;
}

PressureCalibrationRecord PressureCalibrationRecord::createDefault() {
    PressureCalibrationRecord r{};
    r.calibrationRevision = 1U;
    r.data                = PressureCalibrationData::createUncalibrated();
    return r;
}

CalibrationStore::CalibrationStore(storage::IKeyValueStore& kv) : kv_(kv) {}

storage::StorageResult CalibrationStore::saveFloat(FloatCalibrationRecord& rec) {
    uint8_t buf[96];
    storage::BinaryWriter w(buf, sizeof(buf));
    if (rec.calibrationRevision == 0U) {
        rec.calibrationRevision = 1U;
    }
    w.putU32(kCalMagic);
    w.putU16(storage::kSchemaCalibrationCurrent);
    w.putU32(rec.calibrationRevision);
    w.putBool(rec.activeHigh);
    w.putBool(rec.normallyOpen);
    w.putBool(rec.detectsAtOrAbove);
    w.putBool(rec.activeMeansFillDemand);
    w.putU8(static_cast<uint8_t>(rec.role));
    w.putU8(static_cast<uint8_t>(rec.controlMode));
    w.putU32(rec.debounceMs);
    w.putBool(rec.mechanicallySeparatedPositions);
    w.putBool(rec.knownUpperHeightMeters.hasValue());
    w.putF32(rec.knownUpperHeightMeters.valueOr(0.0f));
    w.putBool(rec.knownLowerHeightMeters.hasValue());
    w.putF32(rec.knownLowerHeightMeters.valueOr(0.0f));
    w.putBool(rec.knownUpperVolumeLiters.hasValue());
    w.putF32(rec.knownUpperVolumeLiters.valueOr(0.0f));
    w.putBool(rec.knownLowerVolumeLiters.hasValue());
    w.putF32(rec.knownLowerVolumeLiters.valueOr(0.0f));
    w.putBool(rec.installationVerified);

    const uint32_t crc = storage::crc32Bytes(buf, w.size());
    w.putU32(crc);
    if (!w.ok()) {
        return storage::StorageResult::INVALID_DATA;
    }
    return kv_.putBytes(kKvNamespace, kKeyFloat, buf, w.size());
}

storage::StorageResult CalibrationStore::loadFloat(FloatCalibrationRecord& outRec) {
    uint8_t buf[96];
    size_t len = 0U;
    const storage::StorageResult st = kv_.getBytes(kKvNamespace, kKeyFloat, buf, sizeof(buf), len);
    if (st != storage::StorageResult::SUCCESS) {
        return st;
    }
    if (len < 14U) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    storage::BinaryReader r(buf, len - 4U);
    uint32_t magic  = 0U;
    uint16_t schema = 0U;
    if (!r.getU32(magic) || !r.getU16(schema) || magic != kCalMagic) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    if (schema != storage::kSchemaCalibrationCurrent) {
        return storage::StorageResult::UNSUPPORTED_SCHEMA;
    }
    storage::BinaryReader crcReader(buf + len - 4U, 4U);
    uint32_t storedCrc = 0U;
    crcReader.getU32(storedCrc);
    if (storedCrc != storage::crc32Bytes(buf, len - 4U)) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }

    FloatCalibrationRecord tmp{};
    uint8_t roleU8 = 0U, modeU8 = 0U;
    bool hasUH = false, hasLH = false, hasUV = false, hasLV = false;
    float uh = 0.0f, lh = 0.0f, uv = 0.0f, lv = 0.0f;
    r.getU32(tmp.calibrationRevision);
    r.getBool(tmp.activeHigh);
    r.getBool(tmp.normallyOpen);
    r.getBool(tmp.detectsAtOrAbove);
    r.getBool(tmp.activeMeansFillDemand);
    r.getU8(roleU8);
    r.getU8(modeU8);
    r.getU32(tmp.debounceMs);
    r.getBool(tmp.mechanicallySeparatedPositions);
    r.getBool(hasUH);
    r.getF32(uh);
    r.getBool(hasLH);
    r.getF32(lh);
    r.getBool(hasUV);
    r.getF32(uv);
    r.getBool(hasLV);
    r.getF32(lv);
    r.getBool(tmp.installationVerified);
    if (!r.ok()) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    tmp.role                   = static_cast<sensors::FloatSwitchRole>(roleU8);
    tmp.controlMode            = static_cast<sensors::FloatControlMode>(modeU8);
    tmp.knownUpperHeightMeters = hasUH ? OptionalFloat::some(uh) : OptionalFloat::none();
    tmp.knownLowerHeightMeters = hasLH ? OptionalFloat::some(lh) : OptionalFloat::none();
    tmp.knownUpperVolumeLiters = hasUV ? OptionalFloat::some(uv) : OptionalFloat::none();
    tmp.knownLowerVolumeLiters = hasLV ? OptionalFloat::some(lv) : OptionalFloat::none();
    outRec                     = tmp;
    return storage::StorageResult::SUCCESS;
}

storage::StorageResult CalibrationStore::saveReed(ReedCalibrationRecord& rec) {
    if (rec.table.stepCount > app_config::REED_MAX_CALIBRATION_STEPS) {
        return storage::StorageResult::INVALID_DATA;
    }
    if (rec.table.stepCount > 0U && !rec.table.isValid()) {
        return storage::StorageResult::INVALID_DATA;
    }
    if (rec.calibrationRevision == 0U) {
        rec.calibrationRevision = 1U;
    }

    uint8_t buf[900];
    storage::BinaryWriter w(buf, sizeof(buf));
    w.putU32(kCalMagic);
    w.putU16(storage::kSchemaCalibrationCurrent);
    w.putU32(rec.calibrationRevision);
    w.putF32(rec.table.supplyVoltageMv);
    w.putF32(rec.table.pullupResistanceOhms);
    w.putF32(rec.table.adcLowSaturationMv);
    w.putF32(rec.table.adcHighSaturationMv);
    w.putU8(static_cast<uint8_t>(rec.table.stepCount));
    for (size_t i = 0U; i < rec.table.stepCount; ++i) {
        const ReedStepEntry& s = rec.table.steps[i];
        w.putU8(s.stepId);
        w.putF32(s.nominalResistanceOhms);
        w.putF32(s.expectedVoltageMv);
        w.putF32(s.minVoltageMv);
        w.putF32(s.maxVoltageMv);
        w.putF32(s.levelPercent);
        w.putF32(s.minLevelPercent);
        w.putF32(s.maxLevelPercent);
        w.putBool(s.depthMeters.hasValue());
        w.putF32(s.depthMeters.valueOr(0.0f));
        w.putBool(s.volumeLiters.hasValue());
        w.putF32(s.volumeLiters.valueOr(0.0f));
    }
    w.putU32(storage::crc32Bytes(buf, w.size()));
    if (!w.ok()) {
        return storage::StorageResult::INVALID_DATA;
    }
    return kv_.putBytes(kKvNamespace, kKeyReed, buf, w.size());
}

storage::StorageResult CalibrationStore::loadReed(ReedCalibrationRecord& outRec) {
    uint8_t buf[900];
    size_t len = 0U;
    const storage::StorageResult st = kv_.getBytes(kKvNamespace, kKeyReed, buf, sizeof(buf), len);
    if (st != storage::StorageResult::SUCCESS) {
        return st;
    }
    if (len < 30U) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    storage::BinaryReader crcR(buf + len - 4U, 4U);
    uint32_t storedCrc = 0U;
    crcR.getU32(storedCrc);
    if (storedCrc != storage::crc32Bytes(buf, len - 4U)) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }

    storage::BinaryReader r(buf, len - 4U);
    uint32_t magic = 0U;
    uint16_t sch   = 0U;
    if (!r.getU32(magic) || !r.getU16(sch) || magic != kCalMagic) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    if (sch != storage::kSchemaCalibrationCurrent) {
        return storage::StorageResult::UNSUPPORTED_SCHEMA;
    }

    ReedCalibrationRecord tmp = ReedCalibrationRecord::createDefault();
    uint8_t cnt               = 0U;
    r.getU32(tmp.calibrationRevision);
    r.getF32(tmp.table.supplyVoltageMv);
    r.getF32(tmp.table.pullupResistanceOhms);
    r.getF32(tmp.table.adcLowSaturationMv);
    r.getF32(tmp.table.adcHighSaturationMv);
    r.getU8(cnt);
    if (!r.ok() || cnt > app_config::REED_MAX_CALIBRATION_STEPS) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    tmp.table.stepCount = cnt;
    for (size_t i = 0U; i < cnt; ++i) {
        ReedStepEntry& s = tmp.table.steps[i];
        bool hasD = false, hasV = false;
        float d = 0.0f, v = 0.0f;
        r.getU8(s.stepId);
        r.getF32(s.nominalResistanceOhms);
        r.getF32(s.expectedVoltageMv);
        r.getF32(s.minVoltageMv);
        r.getF32(s.maxVoltageMv);
        r.getF32(s.levelPercent);
        r.getF32(s.minLevelPercent);
        r.getF32(s.maxLevelPercent);
        r.getBool(hasD);
        r.getF32(d);
        r.getBool(hasV);
        r.getF32(v);
        s.depthMeters  = hasD ? OptionalFloat::some(d) : OptionalFloat::none();
        s.volumeLiters = hasV ? OptionalFloat::some(v) : OptionalFloat::none();
    }
    if (!r.ok()) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    outRec = tmp;
    return storage::StorageResult::SUCCESS;
}

storage::StorageResult CalibrationStore::savePressure(PressureCalibrationRecord& rec) {
    if (rec.data.depthPointCount > app_config::PRESSURE_MAX_DEPTH_CAL_POINTS) {
        return storage::StorageResult::INVALID_DATA;
    }
    if (rec.data.calibrated && !rec.data.isValid()) {
        return storage::StorageResult::INVALID_DATA;
    }
    if (rec.calibrationRevision == 0U) {
        rec.calibrationRevision = 1U;
    }

    uint8_t buf[256];
    storage::BinaryWriter w(buf, sizeof(buf));
    w.putU32(kCalMagic);
    w.putU16(storage::kSchemaCalibrationCurrent);
    w.putU32(rec.calibrationRevision);
    w.putBool(rec.data.calibrated);
    w.putI32(rec.data.zeroPressureRaw);
    w.putI32(rec.data.referencePressureRaw);
    w.putF32(rec.data.referencePressurePa);
    w.putU32(rec.data.calibrationTimestampMs);
    w.putBool(rec.data.invertedDirection);
    w.putF32(rec.data.minSafePressurePa);
    w.putF32(rec.data.maxSafePressurePa);
    w.putF32(rec.data.waterDensityKgM3);
    w.putF32(rec.data.gravityMs2);
    w.putF32(rec.data.installationOffsetMeters);
    w.putBool(rec.data.useDepthTable);
    w.putU8(static_cast<uint8_t>(rec.data.depthPointCount));
    for (size_t i = 0U; i < rec.data.depthPointCount; ++i) {
        w.putF32(rec.data.depthPoints[i].pressurePa);
        w.putF32(rec.data.depthPoints[i].depthMeters);
    }
    w.putU32(storage::crc32Bytes(buf, w.size()));
    if (!w.ok()) {
        return storage::StorageResult::INVALID_DATA;
    }
    return kv_.putBytes(kKvNamespace, kKeyPressure, buf, w.size());
}

storage::StorageResult CalibrationStore::loadPressure(PressureCalibrationRecord& outRec) {
    uint8_t buf[256];
    size_t len = 0U;
    const storage::StorageResult st =
        kv_.getBytes(kKvNamespace, kKeyPressure, buf, sizeof(buf), len);
    if (st != storage::StorageResult::SUCCESS) {
        return st;
    }
    if (len < 48U) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    storage::BinaryReader crcR(buf + len - 4U, 4U);
    uint32_t storedCrc = 0U;
    crcR.getU32(storedCrc);
    if (storedCrc != storage::crc32Bytes(buf, len - 4U)) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }

    storage::BinaryReader r(buf, len - 4U);
    uint32_t magic = 0U;
    uint16_t sch   = 0U;
    if (!r.getU32(magic) || !r.getU16(sch) || magic != kCalMagic) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    if (sch != storage::kSchemaCalibrationCurrent) {
        return storage::StorageResult::UNSUPPORTED_SCHEMA;
    }

    PressureCalibrationRecord tmp = PressureCalibrationRecord::createDefault();
    uint8_t ptCount               = 0U;
    r.getU32(tmp.calibrationRevision);
    r.getBool(tmp.data.calibrated);
    r.getI32(tmp.data.zeroPressureRaw);
    r.getI32(tmp.data.referencePressureRaw);
    r.getF32(tmp.data.referencePressurePa);
    r.getU32(tmp.data.calibrationTimestampMs);
    r.getBool(tmp.data.invertedDirection);
    r.getF32(tmp.data.minSafePressurePa);
    r.getF32(tmp.data.maxSafePressurePa);
    r.getF32(tmp.data.waterDensityKgM3);
    r.getF32(tmp.data.gravityMs2);
    r.getF32(tmp.data.installationOffsetMeters);
    r.getBool(tmp.data.useDepthTable);
    r.getU8(ptCount);
    if (!r.ok() || ptCount > app_config::PRESSURE_MAX_DEPTH_CAL_POINTS) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    tmp.data.depthPointCount = ptCount;
    for (size_t i = 0U; i < ptCount; ++i) {
        r.getF32(tmp.data.depthPoints[i].pressurePa);
        r.getF32(tmp.data.depthPoints[i].depthMeters);
    }
    if (!r.ok()) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    outRec = tmp;
    return storage::StorageResult::SUCCESS;
}

storage::StorageResult CalibrationStore::clearSensor(sensors::SensorType sensorType) {
    switch (sensorType) {
        case sensors::SensorType::FLOAT_SWITCH:
            return kv_.removeKey(kKvNamespace, kKeyFloat);
        case sensors::SensorType::RESISTIVE_REED:
            return kv_.removeKey(kKvNamespace, kKeyReed);
        case sensors::SensorType::PRESSURE_HX710:
            return kv_.removeKey(kKvNamespace, kKeyPressure);
        default:
            return storage::StorageResult::INVALID_DATA;
    }
}

storage::StorageResult CalibrationStore::clearAll() {
    kv_.removeKey(kKvNamespace, kKeyFloat);
    kv_.removeKey(kKvNamespace, kKeyReed);
    kv_.removeKey(kKvNamespace, kKeyPressure);
    return storage::StorageResult::SUCCESS;
}

}  // namespace calibration
}  // namespace tankview
