#include "DeviceConfigStore.h"

#include <string.h>

#include "BinaryCodec.h"
#include "SchemaVersions.h"

namespace tankview {
namespace storage {

namespace {
constexpr uint32_t kDeviceCfgMagic = 0x54564346UL;  // "TVCF"
}  // namespace

DeviceConfigurationRecord DeviceConfigurationRecord::createFactoryDefault() {
    DeviceConfigurationRecord c{};
    c.schemaVersion           = kSchemaDeviceConfigCurrent;
    c.configRevision          = 1U;
    c.primarySensor           = sensors::SensorType::FLOAT_SWITCH;  // Factory default
    c.secondarySensor         = sensors::SensorType::NONE;
    c.floatEnabled            = true;
    c.reedEnabled             = false;
    c.pressureEnabled         = false;
    c.floatConfig             = sensors::FloatSwitchConfig::createFactoryDefault();
    c.tankConfig              = tank::TankConfiguration::createUnconfigured();
    c.operatingModePreference = pump::PumpMode::OFF;
    c.pumpConfig              = pump::PumpConfiguration::createSafeDefault();
    c.safetyPolicy            = safety::SafetyPolicyConfig::createProductionDefault();
    c.installationVerified    = false;
    c.displayContrast         = board_config::LCD_CONTRAST_DEFAULT;
    c.displaySleepTimeoutSec  = 0U;
    c.buzzerEnabled           = true;
    return c;
}

bool DeviceConfigurationRecord::validate() const {
    if (!sensors::isUserSelectableSensor(primarySensor) ||
        !sensors::isUserSelectableSensor(secondarySensor)) {
        return false;
    }
    if (primarySensor != sensors::SensorType::NONE && primarySensor == secondarySensor) {
        return false;
    }
    if (operatingModePreference == pump::PumpMode::PREDICTIVE) {
        return false;
    }
    if (pumpConfig.validateForSensor(primarySensor, floatConfig, nullptr) !=
        pump::PumpConfigError::NONE) {
        return false;
    }
    if (!safetyPolicy.validate()) {
        return false;
    }
    return true;
}

DeviceConfigStore::DeviceConfigStore(IKeyValueStore& kv)
    : kv_(kv), lastCommitSeq_(0U), activeSlot_(0U) {}

StorageResult DeviceConfigStore::encodeSlot(const DeviceConfigurationRecord& cfg, uint32_t seq,
                                            uint8_t* outBuf, size_t maxLen, size_t& outLen) const {
    outLen = 0U;
    BinaryWriter w(outBuf, maxLen);
    w.putU32(kDeviceCfgMagic);
    w.putU16(kSchemaDeviceConfigCurrent);
    w.putU32(seq);
    w.putU32(cfg.configRevision);

    // Sensors
    w.putU8(static_cast<uint8_t>(cfg.primarySensor));
    w.putU8(static_cast<uint8_t>(cfg.secondarySensor));
    w.putBool(cfg.floatEnabled);
    w.putBool(cfg.reedEnabled);
    w.putBool(cfg.pressureEnabled);

    // Float switch config
    w.putBool(cfg.floatConfig.enabled);
    w.putBool(cfg.floatConfig.activeHigh);
    w.putBool(cfg.floatConfig.normallyOpen);
    w.putBool(cfg.floatConfig.detectsAtOrAbove);
    w.putBool(cfg.floatConfig.activeMeansFillDemand);
    w.putU8(static_cast<uint8_t>(cfg.floatConfig.role));
    w.putU8(static_cast<uint8_t>(cfg.floatConfig.controlMode));
    w.putU32(cfg.floatConfig.debounceMs);

    // Tank geometry
    w.putU8(static_cast<uint8_t>(cfg.tankConfig.geometry));
    w.putF32(cfg.tankConfig.heightMeters);
    w.putF32(cfg.tankConfig.capacityLiters);
    w.putF32(cfg.tankConfig.minMeasurableDepthMeters);
    w.putF32(cfg.tankConfig.maxMeasurableDepthMeters);
    w.putF32(cfg.tankConfig.sensorOffsetMeters);
    w.putF32(cfg.tankConfig.thresholds.lowLevelPct);
    w.putF32(cfg.tankConfig.thresholds.highLevelPct);
    w.putF32(cfg.tankConfig.thresholds.criticalHighPct);

    // Pump configuration
    w.putU8(static_cast<uint8_t>(cfg.operatingModePreference));
    w.putU8(static_cast<uint8_t>(cfg.pumpConfig.defaultMode));
    w.putF32(cfg.pumpConfig.autoStartThresholdPct);
    w.putF32(cfg.pumpConfig.autoStopThresholdPct);
    w.putU8(static_cast<uint8_t>(cfg.pumpConfig.thresholdBasis));
    w.putU32(cfg.pumpConfig.maxContinuousRuntimeSec);
    w.putU32(cfg.pumpConfig.maxManualRuntimeSec);
    w.putU32(cfg.pumpConfig.minRestartIntervalSec);
    w.putU32(cfg.pumpConfig.startConfirmMs);
    w.putU32(cfg.pumpConfig.stopConfirmMs);
    w.putU32(cfg.pumpConfig.sensorFreshnessLimitMs);
    w.putBool(cfg.pumpConfig.stopOnSensorFault);
    w.putU8(static_cast<uint8_t>(cfg.pumpConfig.powerRestorePolicy));
    w.putBool(cfg.pumpConfig.autoRestartEnabled);
    w.putU8(static_cast<uint8_t>(cfg.pumpConfig.faultResetPolicy));
    w.putU32(cfg.pumpConfig.dailyMaxRuntimeSec);
    w.putU8(cfg.pumpConfig.maxStartsPerHour);
    w.putBool(cfg.pumpConfig.manualControlEnabled);

    // Safety policy parameters (productionPhysicalRelayAllowed & predictive remain hard false)
    w.putBool(cfg.safetyPolicy.filling.enabled);
    w.putU32(cfg.safetyPolicy.filling.startupGracePeriodSec);
    w.putU32(cfg.safetyPolicy.filling.observationWindowSec);
    w.putF32(cfg.safetyPolicy.filling.minExpectedRisePct);
    w.putU32(cfg.safetyPolicy.filling.reedStepTimeoutSec);
    w.putF32(cfg.safetyPolicy.filling.unexpectedDropThresholdPct);
    w.putU8(cfg.safetyPolicy.sensorFaultConfirmCount);
    w.putU8(cfg.safetyPolicy.sensorFaultRecoveryCount);
    w.putU8(cfg.safetyPolicy.floatMaxSwitchesPerMinute);
    w.putF32(cfg.safetyPolicy.pressureMaxStepJumpPct);
    w.putU32(cfg.safetyPolicy.unexpectedResetCooldownSec);
    w.putU32(cfg.safetyPolicy.degradedMaxRuntimeSec);
    w.putU32(cfg.safetyPolicy.defaultMuteDurationSec);

    // Installation, display & indicator prefs
    w.putBool(cfg.installationVerified);
    w.putU8(cfg.displayContrast);
    w.putU16(cfg.displaySleepTimeoutSec);
    w.putBool(cfg.buzzerEnabled);

    w.putU32(crc32Bytes(outBuf, w.size()));
    if (!w.ok()) {
        return StorageResult::INVALID_DATA;
    }
    outLen = w.size();
    return StorageResult::SUCCESS;
}

StorageResult DeviceConfigStore::decodeSlot(const char* key, DeviceConfigurationRecord& outCfg,
                                            uint32_t& outSeq) {
    uint8_t buf[256];
    size_t len = 0U;
    const StorageResult st = kv_.getBytes(kKvNamespace, key, buf, sizeof(buf), len);
    if (st != StorageResult::SUCCESS) {
        return st;
    }
    if (len < 32U) {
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
    if (!r.getU32(magic) || !r.getU16(sch) || magic != kDeviceCfgMagic) {
        return StorageResult::CORRUPTED_RECORD;
    }
    if (sch != kSchemaDeviceConfigCurrent) {
        return StorageResult::UNSUPPORTED_SCHEMA;
    }

    DeviceConfigurationRecord tmp = DeviceConfigurationRecord::createFactoryDefault();
    uint8_t ps = 0U, ss = 0U, fr = 0U, fm = 0U, tg = 0U, om = 0U, dm = 0U, tb = 0U, pr = 0U,
            fp = 0U;

    r.getU32(outSeq);
    r.getU32(tmp.configRevision);
    r.getU8(ps);
    r.getU8(ss);
    r.getBool(tmp.floatEnabled);
    r.getBool(tmp.reedEnabled);
    r.getBool(tmp.pressureEnabled);

    r.getBool(tmp.floatConfig.enabled);
    r.getBool(tmp.floatConfig.activeHigh);
    r.getBool(tmp.floatConfig.normallyOpen);
    r.getBool(tmp.floatConfig.detectsAtOrAbove);
    r.getBool(tmp.floatConfig.activeMeansFillDemand);
    r.getU8(fr);
    r.getU8(fm);
    r.getU32(tmp.floatConfig.debounceMs);

    r.getU8(tg);
    r.getF32(tmp.tankConfig.heightMeters);
    r.getF32(tmp.tankConfig.capacityLiters);
    r.getF32(tmp.tankConfig.minMeasurableDepthMeters);
    r.getF32(tmp.tankConfig.maxMeasurableDepthMeters);
    r.getF32(tmp.tankConfig.sensorOffsetMeters);
    r.getF32(tmp.tankConfig.thresholds.lowLevelPct);
    r.getF32(tmp.tankConfig.thresholds.highLevelPct);
    r.getF32(tmp.tankConfig.thresholds.criticalHighPct);

    r.getU8(om);
    r.getU8(dm);
    r.getF32(tmp.pumpConfig.autoStartThresholdPct);
    r.getF32(tmp.pumpConfig.autoStopThresholdPct);
    r.getU8(tb);
    r.getU32(tmp.pumpConfig.maxContinuousRuntimeSec);
    r.getU32(tmp.pumpConfig.maxManualRuntimeSec);
    r.getU32(tmp.pumpConfig.minRestartIntervalSec);
    r.getU32(tmp.pumpConfig.startConfirmMs);
    r.getU32(tmp.pumpConfig.stopConfirmMs);
    r.getU32(tmp.pumpConfig.sensorFreshnessLimitMs);
    r.getBool(tmp.pumpConfig.stopOnSensorFault);
    r.getU8(pr);
    r.getBool(tmp.pumpConfig.autoRestartEnabled);
    r.getU8(fp);
    r.getU32(tmp.pumpConfig.dailyMaxRuntimeSec);
    r.getU8(tmp.pumpConfig.maxStartsPerHour);
    r.getBool(tmp.pumpConfig.manualControlEnabled);

    r.getBool(tmp.safetyPolicy.filling.enabled);
    r.getU32(tmp.safetyPolicy.filling.startupGracePeriodSec);
    r.getU32(tmp.safetyPolicy.filling.observationWindowSec);
    r.getF32(tmp.safetyPolicy.filling.minExpectedRisePct);
    r.getU32(tmp.safetyPolicy.filling.reedStepTimeoutSec);
    r.getF32(tmp.safetyPolicy.filling.unexpectedDropThresholdPct);
    r.getU8(tmp.safetyPolicy.sensorFaultConfirmCount);
    r.getU8(tmp.safetyPolicy.sensorFaultRecoveryCount);
    r.getU8(tmp.safetyPolicy.floatMaxSwitchesPerMinute);
    r.getF32(tmp.safetyPolicy.pressureMaxStepJumpPct);
    r.getU32(tmp.safetyPolicy.unexpectedResetCooldownSec);
    r.getU32(tmp.safetyPolicy.degradedMaxRuntimeSec);
    r.getU32(tmp.safetyPolicy.defaultMuteDurationSec);

    r.getBool(tmp.installationVerified);
    r.getU8(tmp.displayContrast);
    r.getU16(tmp.displaySleepTimeoutSec);
    r.getBool(tmp.buzzerEnabled);

    if (!r.ok()) {
        return StorageResult::CORRUPTED_RECORD;
    }

    // Migrate legacy pre-Phase-18.1 default contrast (0 or 104) to verified crisp ST7567 contrast (200)
    if (tmp.displayContrast < app_config::DISPLAY_CONTRAST_MIN ||
        tmp.displayContrast > app_config::DISPLAY_CONTRAST_MAX) {
        tmp.displayContrast = app_config::DISPLAY_DEFAULT_CONTRAST;
    }

    tmp.primarySensor                 = static_cast<sensors::SensorType>(ps);
    tmp.secondarySensor               = static_cast<sensors::SensorType>(ss);
    tmp.floatConfig.role              = static_cast<sensors::FloatSwitchRole>(fr);
    tmp.floatConfig.controlMode       = static_cast<sensors::FloatControlMode>(fm);
    tmp.tankConfig.geometry           = static_cast<tank::TankGeometryType>(tg);
    tmp.operatingModePreference       = static_cast<pump::PumpMode>(om);
    tmp.pumpConfig.defaultMode        = static_cast<pump::PumpMode>(dm);
    tmp.pumpConfig.thresholdBasis     = static_cast<pump::ThresholdBasis>(tb);
    tmp.pumpConfig.powerRestorePolicy = static_cast<pump::PowerRestorePolicy>(pr);
    tmp.pumpConfig.faultResetPolicy   = static_cast<pump::FaultResetPolicy>(fp);
    tmp.pumpConfig.predictiveModeEnabled            = false;
    tmp.safetyPolicy.productionPhysicalRelayAllowed = false;
    tmp.safetyPolicy.predictiveActivationAllowed    = false;

    if (!tmp.validate()) {
        return StorageResult::INVALID_DATA;
    }
    outCfg = tmp;
    return StorageResult::SUCCESS;
}

bool DeviceConfigStore::migrateFromLegacyV1(const PersistedSystemConfig& v1,
                                            DeviceConfigurationRecord& outV2) {
    if (!v1.hasValidHeaderAndCrc()) {
        return false;
    }
    DeviceConfigurationRecord v2 = DeviceConfigurationRecord::createFactoryDefault();
    v2.configRevision            = v1.configRevision;
    v2.primarySensor             = v1.sensorConfig.primaryType;
    v2.secondarySensor           = v1.sensorConfig.secondaryType;
    v2.floatEnabled              = v1.sensorConfig.floatConfig.enabled;
    v2.reedEnabled               = v1.sensorConfig.reedConfig.enabled;
    v2.pressureEnabled           = v1.sensorConfig.pressureConfig.enabled;
    v2.floatConfig               = v1.sensorConfig.floatConfig;
    v2.tankConfig                = v1.sensorConfig.tankConfig;
    v2.operatingModePreference   = (v1.operatingModePreference == pump::PumpMode::PREDICTIVE)
                                       ? pump::PumpMode::OFF
                                       : v1.operatingModePreference;
    v2.pumpConfig                = v1.pumpConfig;
    v2.pumpConfig.predictiveModeEnabled = false;
    v2.installationVerified      = v1.installationVerified;
    if (!v2.validate()) {
        return false;
    }
    outV2 = v2;
    return true;
}

ConfigLoadReport DeviceConfigStore::load(DeviceConfigurationRecord& outCfg) {
    ConfigLoadReport rep{StorageResult::NOT_FOUND, false, false, false, false, 0U};

    DeviceConfigurationRecord cfgA{}, cfgB{};
    uint32_t seqA = 0U, seqB = 0U;
    const StorageResult stA = decodeSlot(kKeySlotA, cfgA, seqA);
    const StorageResult stB = decodeSlot(kKeySlotB, cfgB, seqB);

    const bool okA = (stA == StorageResult::SUCCESS);
    const bool okB = (stB == StorageResult::SUCCESS);

    if (okA && okB) {
        if (seqB >= seqA) {
            outCfg              = cfgB;
            activeSlot_         = 1U;
            lastCommitSeq_      = seqB;
        } else {
            outCfg              = cfgA;
            activeSlot_         = 0U;
            lastCommitSeq_      = seqA;
        }
        rep.status          = StorageResult::SUCCESS;
        rep.activeCommitSeq = lastCommitSeq_;
        return rep;
    }

    if (okA || okB) {
        // Recover cleanly from surviving valid slot if the peer slot was corrupted mid-write!
        const StorageResult failedSt = okA ? stB : stA;
        outCfg                       = okA ? cfgA : cfgB;
        activeSlot_                  = okA ? 0U : 1U;
        lastCommitSeq_               = okA ? seqA : seqB;
        rep.status                   = StorageResult::SUCCESS;
        rep.activeCommitSeq          = lastCommitSeq_;
        if (failedSt != StorageResult::NOT_FOUND) {
            rep.recoveredFromBackupSlot = true;
            rep.corruptionDetected      = true;
        }
        return rep;
    }

    // Check for unsupported future schema explicitly (never silently overwrite!)
    if (stA == StorageResult::UNSUPPORTED_SCHEMA || stB == StorageResult::UNSUPPORTED_SCHEMA) {
        outCfg                 = DeviceConfigurationRecord::createFactoryDefault();
        rep.status             = StorageResult::UNSUPPORTED_SCHEMA;
        rep.usedFactoryDefaults = true;
        return rep;
    }

    // Attempt seamless Phase 4/5 v1 migration if neither v2 slot exists
    if (stA == StorageResult::NOT_FOUND && stB == StorageResult::NOT_FOUND) {
        uint8_t rawV1[sizeof(PersistedSystemConfig)];
        size_t lenV1 = 0U;
        if (kv_.getBytes(kLegacyNs, kLegacyKeyV1, rawV1, sizeof(rawV1), lenV1) ==
                StorageResult::SUCCESS &&
            lenV1 == sizeof(PersistedSystemConfig)) {
            PersistedSystemConfig v1{};
            memcpy(&v1, rawV1, sizeof(v1));
            DeviceConfigurationRecord migrated{};
            if (migrateFromLegacyV1(v1, migrated)) {
                outCfg             = migrated;
                save(migrated);
                rep.status         = StorageResult::SUCCESS;
                rep.migratedFromV1 = true;
                rep.activeCommitSeq = lastCommitSeq_;
                return rep;
            }
            outCfg                  = DeviceConfigurationRecord::createFactoryDefault();
            rep.status              = StorageResult::CORRUPTED_RECORD;
            rep.corruptionDetected  = true;
            rep.usedFactoryDefaults = true;
            return rep;
        }

        // Fresh factory unit: apply FLOAT_SWITCH factory defaults
        outCfg                  = DeviceConfigurationRecord::createFactoryDefault();
        rep.status              = StorageResult::NOT_FOUND;
        rep.usedFactoryDefaults = true;
        return rep;
    }

    // Both slots present and corrupted
    outCfg                  = DeviceConfigurationRecord::createFactoryDefault();
    rep.status              = StorageResult::CORRUPTED_RECORD;
    rep.corruptionDetected  = true;
    rep.usedFactoryDefaults = true;
    return rep;
}

StorageResult DeviceConfigStore::save(const DeviceConfigurationRecord& cfg) {
    if (!cfg.validate()) {
        return StorageResult::INVALID_DATA;
    }

    // Alternate slots (A <-> B) so previous valid slot remains intact if power fails mid-write!
    const uint8_t nextSlot  = (lastCommitSeq_ == 0U) ? 0U : static_cast<uint8_t>(1U - activeSlot_);
    const uint32_t nextSeq  = lastCommitSeq_ + 1U;
    const char* targetKey   = (nextSlot == 0U) ? kKeySlotA : kKeySlotB;

    uint8_t buf[256];
    size_t len = 0U;
    const StorageResult enc = encodeSlot(cfg, nextSeq, buf, sizeof(buf), len);
    if (enc != StorageResult::SUCCESS) {
        return enc;
    }
    const StorageResult st = kv_.putBytes(kKvNamespace, targetKey, buf, len);
    if (st != StorageResult::SUCCESS) {
        return st;
    }
    activeSlot_    = nextSlot;
    lastCommitSeq_ = nextSeq;
    return StorageResult::SUCCESS;
}

StorageResult DeviceConfigStore::eraseAll() {
    kv_.removeKey(kKvNamespace, kKeySlotA);
    kv_.removeKey(kKvNamespace, kKeySlotB);
    lastCommitSeq_ = 0U;
    activeSlot_    = 0U;
    return StorageResult::SUCCESS;
}

}  // namespace storage
}  // namespace tankview
