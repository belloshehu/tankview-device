#include "StorageManager.h"

#include <math.h>
#include <string.h>

#include "BinaryCodec.h"
#include "SchemaVersions.h"

namespace tankview {
namespace storage {

namespace {
constexpr const char* kSyncNs  = "tv_meta";
constexpr const char* kSyncKey = "sync_seq";
}  // namespace

StorageManager::StorageManager(IKeyValueStore& kv, IFileSystem& fs, const hal::IClock& clock,
                               timesvc::TimeService& timeService)
    : kv_(kv),
      fs_(fs),
      clock_(clock),
      timeSvc_(timeService),
      retention_(StorageRetentionPolicy::createDefault()),
      configStore_(kv),
      calibrationStore_(kv),
      safetyMetaStore_(kv),
      stats_(&kv),
      sessionsLog_(fs, "/history/sessions", "sess"),
      levelsLog_(fs, "/history/levels", "lvl"),
      floatLog_(fs, "/history/float-transitions", "flt"),
      obsLog_(fs, "/history/observations", "obs"),
      faultsLog_(fs, "/history/faults", "fltrec"),
      eventsLog_(fs, "/history/safety-events", "sevt"),
      learningRepo_(sessionsLog_, levelsLog_, floatLog_, obsLog_),
      deviceConfig_(DeviceConfigurationRecord::createFactoryDefault()),
      safetyMeta_(PersistentSafetyMetadata::createClean()),
      queueCount_(0U),
      nextRecordId_(1U),
      nextSequence_(1U),
      droppedNonCritical_(0U),
      retentionPruneCount_(0U),
      cloudSyncCheckpointSeq_(0U),
      initialized_(false),
      kvReady_(false),
      fsMounted_(false),
      recoveryRequired_(false),
      corruptedRecordsRecovered_(false),
      lastError_(StorageResult::SUCCESS),
      lastFlushMs_(0U),
      lastSuccessWriteMs_(0U),
      lastFlushDurationUs_(0U),
      hasLastLevelSample_(false),
      lastRecordedLevelPct_(0.0f),
      lastRecordedLevelMs_(0U) {
    memset(writeQueue_, 0, sizeof(writeQueue_));
}

StorageInitReport StorageManager::init(const StorageRetentionPolicy& policy) {
    retention_ = policy;
    StorageInitReport rep{};
    rep.kvStatus = kv_.init();
    kvReady_     = (rep.kvStatus == StorageResult::SUCCESS);
    if (!kvReady_) {
        lastError_        = rep.kvStatus;
        recoveryRequired_ = true;
    }

    // Apply active retention segment limits without reassigning log file instances
    sessionsLog_.configureLimits(retention_.maxSegmentBytes, retention_.maxSegmentsPerCategory);
    levelsLog_.configureLimits(retention_.maxSegmentBytes, retention_.maxSegmentsPerCategory);
    floatLog_.configureLimits(retention_.maxSegmentBytes, retention_.maxSegmentsPerCategory);
    obsLog_.configureLimits(retention_.maxSegmentBytes, retention_.maxSegmentsPerCategory);
    faultsLog_.configureLimits(retention_.maxSegmentBytes, retention_.maxSegmentsPerCategory);
    eventsLog_.configureLimits(retention_.maxSegmentBytes, retention_.maxSegmentsPerCategory);

    // Mount LittleFS WITHOUT ever auto-formatting on failure!
    rep.fsStatus = fs_.mount();
    fsMounted_   = (rep.fsStatus == StorageResult::SUCCESS);
    if (!fsMounted_) {
        lastError_        = rep.fsStatus;
        recoveryRequired_ = true;
    } else {
        fs_.ensureDir("/history");
        fs_.ensureDir("/metadata");
        fs_.ensureDir("/models");
        fs_.ensureDir("/www");

        LogRecoveryStats rs{};
        auto recoverLog = [&](HistoricalLogFile& log) {
            LogRecoveryStats s{};
            log.initAndRecover(s);
            if (s.corruptionDetected) {
                corruptedRecordsRecovered_       = true;
                rep.historicalCorruptionRepaired = true;
            }
            rs.validRecords += s.validRecords;
        };
        recoverLog(sessionsLog_);
        recoverLog(levelsLog_);
        recoverLog(floatLog_);
        recoverLog(obsLog_);
        recoverLog(faultsLog_);
        recoverLog(eventsLog_);
        nextRecordId_ = rs.validRecords + 1U;
        nextSequence_ = rs.validRecords + 1U;
    }

    // Load device configuration (dual-slot A/B + Phase 4/5 v1 migration)
    if (kvReady_) {
        rep.configReport = configStore_.load(deviceConfig_);
        stats_.load();
        loadCloudSyncCheckpoint();

        const StorageResult smSt = safetyMetaStore_.load(safetyMeta_);
        if (smSt == StorageResult::SUCCESS) {
            rep.safetyMetadataLoaded = true;
        } else if (smSt == StorageResult::NOT_FOUND) {
            safetyMeta_              = PersistentSafetyMetadata::createClean();
            rep.safetyMetadataLoaded = true;
        } else {
            // Unreadable/corrupted safety metadata -> adopt conservative lockout policy!
            safetyMeta_                 = PersistentSafetyMetadata::createClean();
            safetyMeta_.lockoutActive   = true;
            safetyMeta_.requiredRecovery = fault::FaultRecoveryAction::AUTHORIZED_RESET_REQUIRED;
            rep.safetyMetadataCorrupted = true;
            lastError_                  = smSt;
        }

        // Power-loss interrupted pumping session recovery (Phase 6 Section 11)
        if (safetyMeta_.activeSession.active) {
            const ActiveSessionMarker& m = safetyMeta_.activeSession;
            rep.interruptedSession.recoveredSessionId = m.sessionId;
            rep.interruptedSession.previousBootId     = m.bootId;
            rep.interruptedSession.primarySensor      = m.primarySensor;

            if (m.sessionId == safetyMeta_.lastFinalizedSessionId && m.sessionId != 0U) {
                // Power cut happened right AFTER finalization and BEFORE marker clear!
                // Clear marker cleanly WITHOUT duplicating the session record.
                rep.interruptedSession.duplicateAvoided = true;
                rep.interruptedSession.persistStatus =
                    safetyMetaStore_.clearSessionMarkerAfterFinalize(m.sessionId);
                safetyMeta_.activeSession.active = false;
            } else {
                // True power-interrupted session! Keep relay OFF, record INCOMPLETE session,
                // mark unknown stop time/duration, and exclude from normal learning.
                rep.interruptedSession.interruptedDetected = true;
                PersistedPumpSession rec{};
                rec.sessionId                  = m.sessionId;
                rec.bootId                     = m.bootId;
                rec.startMonoMs                = m.startMonotonicMs;
                rec.stopMonoMs                 = 0U;
                rec.monotonicDurationSec       = 0UL;
                rec.durationKnown              = false;  // Do NOT invent interruption time!
                rec.startWallEpochSec          = m.startWallEpochSec;
                rec.stopWallEpochSec           = 0ULL;
                rec.timeValidity               = m.timeValidity;
                rec.operatingMode              = m.operatingMode;
                rec.configuredPrimarySensor    = m.primarySensor;
                rec.activeMeasurementSource    = m.primarySensor;
                rec.startLevelPct              = m.hasStartLevelPct
                                                     ? OptionalFloat::some(m.startLevelPct)
                                                     : OptionalFloat::none();
                rec.endLevelPct                = OptionalFloat::none();
                rec.startFloatActive           = m.hasStartFloatActive
                                                     ? OptionalBool::some(m.startFloatActive)
                                                     : OptionalBool::none();
                rec.endFloatActive             = OptionalBool::none();
                rec.configRevision             = m.configRevision;
                rec.calibrationRevision        = m.calibrationRevision;
                rec.stopReason                 = pump::PumpStopReason::POWER_INTERRUPTION;
                rec.interrupted                = true;
                rec.normalCompletion           = false;
                rec.dataQuality                = m.simulated ? DataQuality::SIMULATED
                                                             : DataQuality::INCOMPLETE;
                rec.timingLearningEligible     = false;
                rec.volumetricLearningEligible = false;

                StorageResult pSt = StorageResult::NOT_INITIALIZED;
                if (fsMounted_) {
                    HistoricalRecordEnvelope env = buildEnvelope(
                        HistoricalRecordType::PUMP_SESSION, kSchemaPumpSessionCurrent,
                        m.configRevision, m.calibrationRevision, rec.dataQuality, !m.simulated);
                    env.bootId = m.bootId;
                    if (rec.encode(env.payload, sizeof(env.payload), env.payloadLength) ==
                        StorageResult::SUCCESS) {
                        enforceRetentionIfNeeded();
                        pSt = sessionsLog_.append(env);
                    }
                }
                stats_.recordInterruptedSession();
                stats_.forceCheckpoint(clock_.millis());
                safetyMeta_.lastFinalizedSessionId = m.sessionId;
                safetyMeta_.activeSession.active   = false;
                safetyMetaStore_.save(safetyMeta_);
                rep.interruptedSession.persistStatus = pSt;
            }
        }
    } else {
        deviceConfig_ = DeviceConfigurationRecord::createFactoryDefault();
    }

    lastFlushMs_ = clock_.millis();
    initialized_ = true;
    return rep;
}

StorageResult StorageManager::saveDeviceConfig(const DeviceConfigurationRecord& cfg) {
    if (!kvReady_) {
        lastError_ = StorageResult::NOT_INITIALIZED;
        return lastError_;
    }
    const StorageResult st = configStore_.save(cfg);
    if (st == StorageResult::SUCCESS) {
        if (cfg.primarySensor != deviceConfig_.primarySensor ||
            cfg.secondarySensor != deviceConfig_.secondarySensor) {
            stats_.recordSensorConfigChange();
        }
        deviceConfig_       = cfg;
        lastSuccessWriteMs_ = clock_.millis();
    } else {
        lastError_ = st;
    }
    return st;
}

StorageResult StorageManager::persistSafetyMetadata(const PersistentSafetyMetadata& meta) {
    if (!kvReady_) {
        lastError_ = StorageResult::NOT_INITIALIZED;
        return lastError_;
    }
    const StorageResult st = safetyMetaStore_.save(meta);
    if (st == StorageResult::SUCCESS) {
        safetyMeta_         = meta;
        lastSuccessWriteMs_ = clock_.millis();
    } else {
        lastError_ = st;
    }
    return st;
}

StorageResult StorageManager::beginDurablePumpSession(const ActiveSessionMarker& marker) {
    if (!kvReady_) {
        lastError_ = StorageResult::NOT_INITIALIZED;
        return lastError_;
    }
    // Required durable start marker: failure MUST prevent physical pump activation!
    const StorageResult st = safetyMetaStore_.writeSessionStartMarker(marker);
    if (st == StorageResult::SUCCESS) {
        safetyMeta_.activeSession        = marker;
        safetyMeta_.activeSession.active = true;
        stats_.recordPumpStart();
        lastSuccessWriteMs_ = clock_.millis();
    } else {
        lastError_ = st;
    }
    return st;
}

StorageResult StorageManager::finalizeDurablePumpSession(const PersistedPumpSession& session) {
    // Idempotency guard: if power failed after finalization and before marker clear,
    // repeated finalization of the same sessionId MUST NOT duplicate the record.
    if (session.sessionId != 0U && session.sessionId == safetyMeta_.lastFinalizedSessionId) {
        if (safetyMeta_.activeSession.active) {
            safetyMetaStore_.clearSessionMarkerAfterFinalize(session.sessionId);
            safetyMeta_.activeSession.active = false;
        }
        return StorageResult::SUCCESS;
    }

    HistoricalRecordEnvelope env = buildEnvelope(
        HistoricalRecordType::PUMP_SESSION, kSchemaPumpSessionCurrent, session.configRevision,
        session.calibrationRevision, session.dataQuality,
        session.dataQuality != DataQuality::SIMULATED &&
            session.dataQuality != DataQuality::INVALID);
    const StorageResult enc = session.encode(env.payload, sizeof(env.payload), env.payloadLength);
    if (enc != StorageResult::SUCCESS) {
        lastError_ = enc;
        return enc;
    }

    // Persist completed session FIRST, then clear active-session marker ONLY after success.
    StorageResult writeSt = StorageResult::NOT_INITIALIZED;
    if (fsMounted_) {
        enforceRetentionIfNeeded();
        writeSt = sessionsLog_.append(env);
    }
    if (writeSt != StorageResult::SUCCESS) {
        lastError_ = writeSt;
        return writeSt;
    }

    if (session.interrupted) {
        stats_.recordInterruptedSession();
    } else {
        stats_.recordCompletedSession(session.monotonicDurationSec, session.normalCompletion);
    }

    safetyMeta_.lastFinalizedSessionId = session.sessionId;
    safetyMeta_.activeSession.active   = false;
    if (kvReady_) {
        safetyMetaStore_.clearSessionMarkerAfterFinalize(session.sessionId);
    }
    lastSuccessWriteMs_ = clock_.millis();
    return StorageResult::SUCCESS;
}

HistoricalRecordEnvelope StorageManager::buildEnvelope(HistoricalRecordType type,
                                                       uint16_t schemaVer, uint32_t configRev,
                                                       uint32_t calRev, DataQuality quality,
                                                       bool syncEligible) {
    const timesvc::TimeStampRecord ts = timeSvc_.now();
    HistoricalRecordEnvelope env{};
    env.recordId            = nextRecordId_++;
    env.sequenceNumber      = nextSequence_++;
    env.recordType          = type;
    env.schemaVersion       = schemaVer;
    env.bootId              = ts.bootId;
    env.monotonicMs         = ts.monotonicMs;
    env.wallClockEpochSec   = ts.wallClockEpochSec;
    env.timeValidity        = ts.validity;
    env.configRevision      = configRev;
    env.calibrationRevision = calRev;
    env.dataQuality         = quality;
    env.syncEligible        = syncEligible && (quality != DataQuality::SIMULATED);
    return env;
}

StorageResult StorageManager::enqueueEnvelope(const HistoricalRecordEnvelope& env, uint8_t priority) {
    if (!initialized_) {
        return StorageResult::NOT_INITIALIZED;
    }
    if (queueCount_ >= app_config::STORAGE_WRITE_QUEUE_CAPACITY) {
        // Queue exhaustion policy (Section 31):
        // Critical metadata/faults (priority 0) evict oldest noncritical item (priority 1);
        // noncritical records are dropped explicitly and counted.
        if (priority == 0U) {
            for (size_t i = 0U; i < queueCount_; ++i) {
                if (writeQueue_[i].priority > 0U) {
                    for (size_t j = i + 1U; j < queueCount_; ++j) {
                        writeQueue_[j - 1U] = writeQueue_[j];
                    }
                    writeQueue_[queueCount_ - 1U] = {env, priority};
                    ++droppedNonCritical_;
                    return StorageResult::SUCCESS;
                }
            }
            return StorageResult::BUSY;
        }
        ++droppedNonCritical_;
        return StorageResult::BUSY;
    }
    writeQueue_[queueCount_++] = {env, priority};
    return StorageResult::SUCCESS;
}

StorageResult StorageManager::enqueueWaterLevel(const PersistedWaterLevelRecord& rec,
                                                uint32_t configRevision, bool simulated) {
    const DataQuality q = simulated
                              ? DataQuality::SIMULATED
                              : (rec.measurementValid ? DataQuality::VALID : DataQuality::INVALID);
    HistoricalRecordEnvelope env = buildEnvelope(HistoricalRecordType::WATER_LEVEL,
                                                 kSchemaWaterLevelCurrent, configRevision,
                                                 rec.calibrationRevision, q, !simulated);
    const StorageResult enc = rec.encode(env.payload, sizeof(env.payload), env.payloadLength);
    if (enc != StorageResult::SUCCESS) {
        return enc;
    }
    return enqueueEnvelope(env, 1U /* noncritical */);
}

StorageResult StorageManager::enqueueFloatTransition(const PersistedFloatTransitionRecord& rec,
                                                     uint32_t configRevision, uint32_t calRevision,
                                                     bool simulated) {
    const DataQuality q = simulated
                              ? DataQuality::SIMULATED
                              : (rec.measurementValid ? DataQuality::VALID : DataQuality::DEGRADED);
    HistoricalRecordEnvelope env = buildEnvelope(HistoricalRecordType::FLOAT_TRANSITION,
                                                 kSchemaFloatTransitionCurrent, configRevision,
                                                 calRevision, q, !simulated);
    const StorageResult enc = rec.encode(env.payload, sizeof(env.payload), env.payloadLength);
    if (enc != StorageResult::SUCCESS) {
        return enc;
    }
    return enqueueEnvelope(env, 1U);
}

StorageResult StorageManager::enqueueConsumptionObservation(
    const PersistedConsumptionObservation& rec, uint32_t configRevision, uint32_t calRevision,
    bool simulated) {
    const DataQuality q = simulated ? DataQuality::SIMULATED : DataQuality::VALID;
    HistoricalRecordEnvelope env =
        buildEnvelope(HistoricalRecordType::CONSUMPTION_OBSERVATION, kSchemaConsumptionObsCurrent,
                      configRevision, calRevision, q, !simulated);
    const StorageResult enc = rec.encode(env.payload, sizeof(env.payload), env.payloadLength);
    if (enc != StorageResult::SUCCESS) {
        return enc;
    }
    return enqueueEnvelope(env, 1U);
}

StorageResult StorageManager::enqueueFaultRecord(const PersistedFaultRecord& rec,
                                                 uint32_t configRevision, bool simulated) {
    const DataQuality q          = simulated ? DataQuality::SIMULATED : DataQuality::VALID;
    HistoricalRecordEnvelope env = buildEnvelope(
        HistoricalRecordType::FAULT_RECORD, kSchemaFaultRecordCurrent, configRevision, 0U, q,
        !simulated);
    const StorageResult enc = rec.encode(env.payload, sizeof(env.payload), env.payloadLength);
    if (enc != StorageResult::SUCCESS) {
        return enc;
    }
    const uint8_t prio = (rec.severity == fault::FaultSeverity::CRITICAL) ? 0U : 1U;
    return enqueueEnvelope(env, prio);
}

bool StorageManager::shouldRecordWaterLevel(float levelPct, bool levelValid,
                                            WaterLevelTrigger trigger, hal::TimeMs nowMs) const {
    // Always preserve important operational transitions immediately
    if (trigger == WaterLevelTrigger::PUMP_START || trigger == WaterLevelTrigger::PUMP_STOP ||
        trigger == WaterLevelTrigger::SOURCE_CHANGE ||
        trigger == WaterLevelTrigger::THRESHOLD_CROSSING ||
        trigger == WaterLevelTrigger::FAULT_EVENT) {
        return true;
    }
    if (!hasLastLevelSample_) {
        return true;
    }
    if ((nowMs - lastRecordedLevelMs_) >= (retention_.periodicLevelIntervalSec * 1000UL)) {
        return true;
    }
    if (levelValid && fabsf(levelPct - lastRecordedLevelPct_) >= retention_.significantLevelDeltaPct) {
        return true;
    }
    return false;
}

void StorageManager::markWaterLevelRecorded(float levelPct, bool levelValid, hal::TimeMs nowMs) {
    hasLastLevelSample_   = true;
    lastRecordedLevelMs_  = nowMs;
    if (levelValid) {
        lastRecordedLevelPct_ = levelPct;
    }
}

void StorageManager::enforceRetentionIfNeeded() {
    if (!fsMounted_) {
        return;
    }
    const uint32_t total = fs_.totalBytes();
    if (total == 0UL) {
        return;
    }
    const uint32_t budgetByPct = (total / 100UL) * retention_.maxFsUsagePct;
    const uint32_t budgetByRes =
        (total > retention_.reservedBytes) ? (total - retention_.reservedBytes) : 0UL;
    const uint32_t maxAllowed = (budgetByPct < budgetByRes) ? budgetByPct : budgetByRes;

    // Priority-based pruning: detailed water levels pruned FIRST; critical safety metadata NEVER pruned!
    HistoricalLogFile* pruneOrder[6] = {&levelsLog_, &obsLog_,      &floatLog_,
                                        &eventsLog_, &sessionsLog_, &faultsLog_};
    for (size_t i = 0U; i < 6U && fs_.usedBytes() > maxAllowed; ++i) {
        if (pruneOrder[i]->pruneOldestSegment() == StorageResult::SUCCESS) {
            ++retentionPruneCount_;
        }
    }
}

StorageResult StorageManager::writeEnvelopeToLog(const HistoricalRecordEnvelope& env) {
    if (!fsMounted_) {
        return StorageResult::NOT_INITIALIZED;
    }
    enforceRetentionIfNeeded();
    switch (env.recordType) {
        case HistoricalRecordType::PUMP_SESSION:
            return sessionsLog_.append(env);
        case HistoricalRecordType::WATER_LEVEL:
            return levelsLog_.append(env);
        case HistoricalRecordType::FLOAT_TRANSITION:
            return floatLog_.append(env);
        case HistoricalRecordType::CONSUMPTION_OBSERVATION:
            return obsLog_.append(env);
        case HistoricalRecordType::FAULT_RECORD:
            return faultsLog_.append(env);
        case HistoricalRecordType::SAFETY_EVENT:
            return eventsLog_.append(env);
        default:
            return StorageResult::INVALID_DATA;
    }
}

StorageResult StorageManager::flushPendingWrites() {
    if (!initialized_) {
        return StorageResult::NOT_INITIALIZED;
    }
    if (queueCount_ == 0U) {
        return StorageResult::SUCCESS;
    }
    if (!fsMounted_) {
        lastError_ = StorageResult::NOT_INITIALIZED;
        return lastError_;
    }

    const hal::TimeUs t0   = clock_.micros();
    StorageResult finalSt  = StorageResult::SUCCESS;
    size_t flushed         = 0U;

    for (size_t i = 0U; i < queueCount_; ++i) {
        const StorageResult st = writeEnvelopeToLog(writeQueue_[i].envelope);
        if (st != StorageResult::SUCCESS) {
            finalSt    = st;
            lastError_ = st;
            break;
        }
        ++flushed;
    }

    if (flushed > 0U) {
        const size_t remaining = queueCount_ - flushed;
        for (size_t i = 0U; i < remaining; ++i) {
            writeQueue_[i] = writeQueue_[flushed + i];
        }
        queueCount_         = remaining;
        lastSuccessWriteMs_ = clock_.millis();
    }

    lastFlushDurationUs_ = clock_.micros() - t0;
    lastFlushMs_         = clock_.millis();
    return finalSt;
}

void StorageManager::tick() {
    if (!initialized_) {
        return;
    }
    const hal::TimeMs nowMs = clock_.millis();

    // Flush batch if flush interval reached OR queue has >= 50% fill or critical record waiting
    bool hasCritical = false;
    for (size_t i = 0U; i < queueCount_; ++i) {
        if (writeQueue_[i].priority == 0U) {
            hasCritical = true;
            break;
        }
    }
    const bool intervalDue = (nowMs - lastFlushMs_) >= (retention_.flushIntervalSec * 1000UL);
    if (queueCount_ > 0U &&
        (hasCritical || intervalDue ||
         queueCount_ >= (app_config::STORAGE_WRITE_QUEUE_CAPACITY / 2U))) {
        flushPendingWrites();
    }

    if (kvReady_) {
        stats_.checkpointIfDue(nowMs, retention_.statsCheckpointIntervalSec);
    }
}

StorageResult StorageManager::resetUserPreferences() {
    DeviceConfigurationRecord cfg = deviceConfig_;
    cfg.displayContrast           = board_config::LCD_CONTRAST_DEFAULT;
    cfg.displaySleepTimeoutSec    = 0U;
    cfg.buzzerEnabled             = true;
    cfg.operatingModePreference   = pump::PumpMode::OFF;
    ++cfg.configRevision;
    return saveDeviceConfig(cfg);
}

StorageResult StorageManager::resetSensorConfiguration() {
    DeviceConfigurationRecord cfg = deviceConfig_;
    cfg.primarySensor             = sensors::SensorType::FLOAT_SWITCH;  // Factory default
    cfg.secondarySensor           = sensors::SensorType::NONE;
    cfg.floatEnabled              = true;
    cfg.reedEnabled               = false;
    cfg.pressureEnabled           = false;
    cfg.floatConfig               = sensors::FloatSwitchConfig::createFactoryDefault();
    cfg.pumpConfig.thresholdBasis = pump::ThresholdBasis::FLOAT_SWITCH_STATE;
    cfg.installationVerified      = false;
    ++cfg.configRevision;
    return saveDeviceConfig(cfg);
}

StorageResult StorageManager::clearCalibrations(sensors::SensorType sensorType) {
    return calibrationStore_.clearSensor(sensorType);
}

StorageResult StorageManager::clearAllCalibrations() {
    return calibrationStore_.clearAll();
}

StorageResult StorageManager::clearHistoricalRecords() {
    queueCount_ = 0U;
    if (!fsMounted_) {
        return StorageResult::NOT_INITIALIZED;
    }
    sessionsLog_.clearAll();
    levelsLog_.clearAll();
    floatLog_.clearAll();
    obsLog_.clearAll();
    faultsLog_.clearAll();
    eventsLog_.clearAll();
    return StorageResult::SUCCESS;
}

StorageResult StorageManager::resetOperationalStatistics() {
    return stats_.reset();
}

StorageResult StorageManager::fullFactoryReset(bool hasUnresolvedCriticalLockout) {
    // Restore FLOAT_SWITCH factory default config, clear calibrations, history & stats.
    // SAFETY INVARIANT (Section 16 & 27): Factory reset MUST NEVER clear an unresolved
    // persistent critical safety lockout!
    deviceConfig_ = DeviceConfigurationRecord::createFactoryDefault();
    configStore_.eraseAll();
    const StorageResult cfgSt = configStore_.save(deviceConfig_);
    calibrationStore_.clearAll();
    if (fsMounted_) {
        clearHistoricalRecords();
    }
    stats_.reset();

    if (!hasUnresolvedCriticalLockout && !safetyMeta_.lockoutActive) {
        safetyMeta_ = PersistentSafetyMetadata::createClean();
        safetyMetaStore_.save(safetyMeta_);
    }
    return cfgSt;
}

void StorageManager::loadCloudSyncCheckpoint() {
    uint8_t buf[8];
    size_t len = 0U;
    if (kv_.getBytes(kSyncNs, kSyncKey, buf, sizeof(buf), len) == StorageResult::SUCCESS &&
        len == 8U) {
        BinaryReader r(buf, len);
        uint32_t seq = 0U, crc = 0U;
        if (r.getU32(seq) && r.getU32(crc) && crc == crc32Bytes(buf, 4U)) {
            cloudSyncCheckpointSeq_ = seq;
        }
    }
}

StorageResult StorageManager::advanceCloudSyncCheckpoint(uint32_t syncedSequence) {
    if (!kvReady_) {
        return StorageResult::NOT_INITIALIZED;
    }
    if (syncedSequence < cloudSyncCheckpointSeq_) {
        return StorageResult::INVALID_DATA;
    }
    uint8_t buf[8];
    BinaryWriter w(buf, sizeof(buf));
    w.putU32(syncedSequence);
    w.putU32(crc32Bytes(buf, 4U));
    const StorageResult st = kv_.putBytes(kSyncNs, kSyncKey, buf, sizeof(buf));
    if (st == StorageResult::SUCCESS) {
        cloudSyncCheckpointSeq_ = syncedSequence;
    }
    return st;
}

StorageResult StorageManager::computeAggregate(stats::AggregationWindowMode mode,
                                               stats::HistoricalAggregateSummary& outSummary,
                                               uint32_t targetBootId) const {
    if (!fsMounted_) {
        return StorageResult::NOT_INITIALIZED;
    }
    return stats::HistoricalAggregator::compute(mode, timeSvc_, sessionsLog_, levelsLog_,
                                                faultsLog_, outSummary, targetBootId);
}

StorageTelemetrySnapshot StorageManager::getTelemetrySnapshot() const {
    StorageTelemetrySnapshot t{};
    t.initialized               = initialized_;
    t.kvReady                   = kvReady_;
    t.fsMounted                 = fsMounted_;
    t.recoveryRequired          = recoveryRequired_;
    t.corruptedRecordsRecovered = corruptedRecordsRecovered_;

    t.totalCapacityBytes     = fsMounted_ ? fs_.totalBytes() : 0UL;
    t.usedCapacityBytes      = fsMounted_ ? fs_.usedBytes() : 0UL;
    t.availableCapacityBytes = fsMounted_ ? fs_.freeBytes() : 0UL;
    t.reservedCapacityBytes  = retention_.reservedBytes;
    t.usedCapacityPct        = (t.totalCapacityBytes > 0UL)
                                   ? static_cast<uint8_t>((t.usedCapacityBytes * 100UL) /
                                                          t.totalCapacityBytes)
                                   : 0U;

    t.sessionRecordCount         = sessionsLog_.getValidRecordCount();
    t.waterLevelRecordCount      = levelsLog_.getValidRecordCount();
    t.floatTransitionRecordCount = floatLog_.getValidRecordCount();
    t.consumptionObsRecordCount  = obsLog_.getValidRecordCount();
    t.faultRecordCount           = faultsLog_.getValidRecordCount();
    t.safetyEventRecordCount     = eventsLog_.getValidRecordCount();
    t.totalHistoricalRecords     = t.sessionRecordCount + t.waterLevelRecordCount +
                                   t.floatTransitionRecordCount + t.consumptionObsRecordCount +
                                   t.faultRecordCount + t.safetyEventRecordCount;

    t.pendingWriteCount       = queueCount_;
    t.droppedNonCriticalCount = droppedNonCritical_;
    t.retentionPruneCount     = retentionPruneCount_;
    t.totalKvWrites           = kv_.getWriteCount();
    t.totalFsWrites           = fs_.getWriteCount();
    t.totalBytesWritten       = kv_.getBytesWritten() + fs_.getBytesWritten();
    t.lastSuccessfulWriteMs   = lastSuccessWriteMs_;
    t.lastFlushDurationUs     = lastFlushDurationUs_;
    t.lastError               = lastError_;

    t.schemas                = StorageSchemaSnapshot::current();
    t.configRevision         = deviceConfig_.configRevision;
    t.timeValidity           = timeSvc_.getValidity();
    t.cloudSyncCheckpointSeq = cloudSyncCheckpointSeq_;
    return t;
}

}  // namespace storage
}  // namespace tankview
