#include "SafetyMetadataStore.h"

#include "BinaryCodec.h"
#include "SchemaVersions.h"

namespace tankview {
namespace storage {

namespace {
constexpr uint32_t kSafetyMetaMagic = 0x5456534DUL;  // "TVSM"
}  // namespace

SafetyMetadataStore::SafetyMetadataStore(IKeyValueStore& kv) : kv_(kv) {}

StorageResult SafetyMetadataStore::save(const PersistentSafetyMetadata& meta) {
    uint8_t buf[160];
    BinaryWriter w(buf, sizeof(buf));
    w.putU32(kSafetyMetaMagic);
    w.putU16(kSchemaSafetyMetadataCurrent);
    w.putBool(meta.lockoutActive);
    const uint8_t cnt = (meta.latchedFaultCount > kMaxPersistedLockoutFaults)
                            ? static_cast<uint8_t>(kMaxPersistedLockoutFaults)
                            : meta.latchedFaultCount;
    w.putU8(cnt);
    for (size_t i = 0U; i < kMaxPersistedLockoutFaults; ++i) {
        w.putU16(static_cast<uint16_t>(meta.latchedFaultCodes[i]));
    }
    w.putU8(static_cast<uint8_t>(meta.requiredRecovery));
    w.putU32(meta.unexpectedResetCount);
    w.putU8(static_cast<uint8_t>(meta.lastShutdownReason));
    w.putU32(meta.configRevision);
    w.putU32(meta.lastFinalizedSessionId);

    // Active session start marker
    const ActiveSessionMarker& s = meta.activeSession;
    w.putBool(s.active);
    w.putU32(s.sessionId);
    w.putU32(s.bootId);
    w.putU32(s.startMonotonicMs);
    w.putU64(s.startWallEpochSec);
    w.putU8(static_cast<uint8_t>(s.timeValidity));
    w.putU32(s.configRevision);
    w.putU32(s.calibrationRevision);
    w.putU8(static_cast<uint8_t>(s.primarySensor));
    w.putU8(static_cast<uint8_t>(s.operatingMode));
    w.putBool(s.hasStartLevelPct);
    w.putF32(s.startLevelPct);
    w.putBool(s.hasStartFloatActive);
    w.putBool(s.startFloatActive);
    w.putBool(s.simulated);

    w.putU32(crc32Bytes(buf, w.size()));
    if (!w.ok()) {
        return StorageResult::INVALID_DATA;
    }
    return kv_.putBytes(kKvNamespace, kKeyMeta, buf, w.size());
}

StorageResult SafetyMetadataStore::load(PersistentSafetyMetadata& outMeta) {
    uint8_t buf[160];
    size_t len = 0U;
    const StorageResult st = kv_.getBytes(kKvNamespace, kKeyMeta, buf, sizeof(buf), len);
    if (st != StorageResult::SUCCESS) {
        return st;
    }
    if (len < 40U) {
        return StorageResult::CORRUPTED_RECORD;
    }
    BinaryReader crcR(buf + len - 4U, 4U);
    uint32_t storedCrc = 0U;
    crcR.getU32(storedCrc);
    if (storedCrc != crc32Bytes(buf, len - 4U)) {
        return StorageResult::CORRUPTED_RECORD;
    }

    BinaryReader r(buf, len - 4U);
    uint32_t magic = 0U;
    uint16_t sch   = 0U;
    if (!r.getU32(magic) || !r.getU16(sch) || magic != kSafetyMetaMagic) {
        return StorageResult::CORRUPTED_RECORD;
    }
    if (sch != kSchemaSafetyMetadataCurrent) {
        return StorageResult::UNSUPPORTED_SCHEMA;
    }

    PersistentSafetyMetadata tmp = PersistentSafetyMetadata::createClean();
    uint8_t recU8 = 0U, stopU8 = 0U, tvU8 = 0U, psU8 = 0U, pmU8 = 0U;
    r.getBool(tmp.lockoutActive);
    r.getU8(tmp.latchedFaultCount);
    if (tmp.latchedFaultCount > kMaxPersistedLockoutFaults) {
        return StorageResult::CORRUPTED_RECORD;
    }
    for (size_t i = 0U; i < kMaxPersistedLockoutFaults; ++i) {
        uint16_t fc = 0U;
        r.getU16(fc);
        tmp.latchedFaultCodes[i] = static_cast<fault::FaultCode>(fc);
    }
    r.getU8(recU8);
    r.getU32(tmp.unexpectedResetCount);
    r.getU8(stopU8);
    r.getU32(tmp.configRevision);
    r.getU32(tmp.lastFinalizedSessionId);

    ActiveSessionMarker& s = tmp.activeSession;
    r.getBool(s.active);
    r.getU32(s.sessionId);
    r.getU32(s.bootId);
    r.getU32(s.startMonotonicMs);
    r.getU64(s.startWallEpochSec);
    r.getU8(tvU8);
    r.getU32(s.configRevision);
    r.getU32(s.calibrationRevision);
    r.getU8(psU8);
    r.getU8(pmU8);
    r.getBool(s.hasStartLevelPct);
    r.getF32(s.startLevelPct);
    r.getBool(s.hasStartFloatActive);
    r.getBool(s.startFloatActive);
    r.getBool(s.simulated);

    if (!r.ok()) {
        return StorageResult::CORRUPTED_RECORD;
    }
    tmp.requiredRecovery   = static_cast<fault::FaultRecoveryAction>(recU8);
    tmp.lastShutdownReason = static_cast<pump::PumpStopReason>(stopU8);
    s.timeValidity         = static_cast<timesvc::TimeValidity>(tvU8);
    s.primarySensor        = static_cast<sensors::SensorType>(psU8);
    s.operatingMode        = static_cast<pump::PumpMode>(pmU8);
    outMeta                = tmp;
    return StorageResult::SUCCESS;
}

StorageResult SafetyMetadataStore::writeSessionStartMarker(const ActiveSessionMarker& marker) {
    PersistentSafetyMetadata meta = PersistentSafetyMetadata::createClean();
    const StorageResult loadSt    = load(meta);
    if (loadSt != StorageResult::SUCCESS && loadSt != StorageResult::NOT_FOUND) {
        return loadSt;
    }
    meta.activeSession        = marker;
    meta.activeSession.active = true;
    return save(meta);
}

StorageResult SafetyMetadataStore::clearSessionMarkerAfterFinalize(uint32_t finalizedSessionId) {
    PersistentSafetyMetadata meta = PersistentSafetyMetadata::createClean();
    const StorageResult loadSt    = load(meta);
    if (loadSt != StorageResult::SUCCESS && loadSt != StorageResult::NOT_FOUND) {
        return loadSt;
    }
    meta.activeSession.active   = false;
    meta.lastFinalizedSessionId = finalizedSessionId;
    return save(meta);
}

}  // namespace storage
}  // namespace tankview
