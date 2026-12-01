#include "LearningDataRepository.h"

namespace tankview {
namespace learning {

LearningDataRepository::LearningDataRepository(const storage::HistoricalLogFile& sessionLog,
                                               const storage::HistoricalLogFile& levelLog,
                                               const storage::HistoricalLogFile& floatLog,
                                               const storage::HistoricalLogFile& obsLog)
    : sessionLog_(sessionLog), levelLog_(levelLog), floatLog_(floatLog), obsLog_(obsLog) {}

storage::StorageResult LearningDataRepository::querySessions(
    const LearningQueryFilter& filter, storage::PersistedPumpSession* outBuf,
    size_t& outCount) const {
    outCount = 0U;
    if (outBuf == nullptr || filter.maxResults == 0U) {
        return storage::StorageResult::INVALID_DATA;
    }

    struct Ctx {
        const LearningQueryFilter* f;
        storage::PersistedPumpSession* out;
        size_t matched;
        size_t written;
    };
    Ctx ctx{&filter, outBuf, 0U, 0U};

    size_t visited = 0U;
    const storage::StorageResult st = sessionLog_.iterateAll(
        [](const storage::HistoricalRecordEnvelope& env, void* u) -> bool {
            Ctx* c = static_cast<Ctx*>(u);
            if (c->f->excludeSimulated && env.dataQuality == storage::DataQuality::SIMULATED) {
                return true;
            }
            storage::PersistedPumpSession s{};
            if (storage::PersistedPumpSession::decode(env.payload, env.payloadLength, s) !=
                storage::StorageResult::SUCCESS) {
                return true;
            }
            if (c->f->sensorType != sensors::SensorType::NONE &&
                s.configuredPrimarySensor != c->f->sensorType) {
                return true;
            }
            if (c->f->configRevision != 0U && s.configRevision != c->f->configRevision) {
                return true;
            }
            if (c->f->calibrationRevision != 0U &&
                s.calibrationRevision != c->f->calibrationRevision) {
                return true;
            }
            if (c->f->requireTimingEligible && !s.timingLearningEligible) {
                return true;
            }
            if (c->f->requireVolumetricEligible && !s.volumetricLearningEligible) {
                return true;
            }
            if (c->matched >= c->f->offset && c->written < c->f->maxResults) {
                c->out[c->written++] = s;
            }
            ++c->matched;
            return c->written < c->f->maxResults;
        },
        &ctx, visited);
    outCount = ctx.written;
    return st;
}

storage::StorageResult LearningDataRepository::queryAbnormalSessions(
    size_t offset, size_t maxResults, bool excludeSimulated, storage::PersistedPumpSession* outBuf,
    size_t& outCount) const {
    outCount = 0U;
    if (outBuf == nullptr || maxResults == 0U) {
        return storage::StorageResult::INVALID_DATA;
    }

    struct Ctx {
        size_t offset;
        size_t maxResults;
        bool   excludeSim;
        storage::PersistedPumpSession* out;
        size_t matched;
        size_t written;
    };
    Ctx ctx{offset, maxResults, excludeSimulated, outBuf, 0U, 0U};
    size_t visited = 0U;
    const storage::StorageResult st = sessionLog_.iterateAll(
        [](const storage::HistoricalRecordEnvelope& env, void* u) -> bool {
            Ctx* c = static_cast<Ctx*>(u);
            if (c->excludeSim && env.dataQuality == storage::DataQuality::SIMULATED) {
                return true;
            }
            storage::PersistedPumpSession s{};
            if (storage::PersistedPumpSession::decode(env.payload, env.payloadLength, s) !=
                storage::StorageResult::SUCCESS) {
                return true;
            }
            if (!s.normalCompletion || s.interrupted) {
                if (c->matched >= c->offset && c->written < c->maxResults) {
                    c->out[c->written++] = s;
                }
                ++c->matched;
            }
            return c->written < c->maxResults;
        },
        &ctx, visited);
    outCount = ctx.written;
    return st;
}

storage::StorageResult LearningDataRepository::queryValidFloatTransitions(
    uint32_t configRevision, bool excludeSimulated, size_t offset, size_t maxResults,
    storage::PersistedFloatTransitionRecord* outBuf, size_t& outCount) const {
    outCount = 0U;
    if (outBuf == nullptr || maxResults == 0U) {
        return storage::StorageResult::INVALID_DATA;
    }

    struct Ctx {
        uint32_t cfgRev;
        bool     excludeSim;
        size_t   offset;
        size_t   maxResults;
        storage::PersistedFloatTransitionRecord* out;
        size_t   matched;
        size_t   written;
    };
    Ctx ctx{configRevision, excludeSimulated, offset, maxResults, outBuf, 0U, 0U};
    size_t visited = 0U;
    const storage::StorageResult st = floatLog_.iterateAll(
        [](const storage::HistoricalRecordEnvelope& env, void* u) -> bool {
            Ctx* c = static_cast<Ctx*>(u);
            if (c->excludeSim && env.dataQuality == storage::DataQuality::SIMULATED) {
                return true;
            }
            if (c->cfgRev != 0U && env.configRevision != c->cfgRev) {
                return true;
            }
            storage::PersistedFloatTransitionRecord f{};
            if (storage::PersistedFloatTransitionRecord::decode(env.payload, env.payloadLength, f) !=
                storage::StorageResult::SUCCESS) {
                return true;
            }
            if (f.measurementValid) {
                if (c->matched >= c->offset && c->written < c->maxResults) {
                    c->out[c->written++] = f;
                }
                ++c->matched;
            }
            return c->written < c->maxResults;
        },
        &ctx, visited);
    outCount = ctx.written;
    return st;
}

storage::StorageResult LearningDataRepository::queryLevelObservations(
    sensors::SensorType sensorType, uint32_t calibrationRevision, bool excludeSimulated,
    size_t offset, size_t maxResults, storage::PersistedWaterLevelRecord* outBuf,
    size_t& outCount) const {
    outCount = 0U;
    if (outBuf == nullptr || maxResults == 0U) {
        return storage::StorageResult::INVALID_DATA;
    }

    struct Ctx {
        sensors::SensorType stype;
        uint32_t            calRev;
        bool                excludeSim;
        size_t              offset;
        size_t              maxResults;
        storage::PersistedWaterLevelRecord* out;
        size_t              matched;
        size_t              written;
    };
    Ctx ctx{sensorType, calibrationRevision, excludeSimulated, offset, maxResults, outBuf, 0U, 0U};
    size_t visited = 0U;
    const storage::StorageResult st = levelLog_.iterateAll(
        [](const storage::HistoricalRecordEnvelope& env, void* u) -> bool {
            Ctx* c = static_cast<Ctx*>(u);
            if (c->excludeSim && env.dataQuality == storage::DataQuality::SIMULATED) {
                return true;
            }
            storage::PersistedWaterLevelRecord w{};
            if (storage::PersistedWaterLevelRecord::decode(env.payload, env.payloadLength, w) !=
                storage::StorageResult::SUCCESS) {
                return true;
            }
            if (c->stype != sensors::SensorType::NONE && w.sensorType != c->stype) {
                return true;
            }
            if (c->calRev != 0U && w.calibrationRevision != c->calRev) {
                return true;
            }
            if (w.measurementValid) {
                if (c->matched >= c->offset && c->written < c->maxResults) {
                    c->out[c->written++] = w;
                }
                ++c->matched;
            }
            return c->written < c->maxResults;
        },
        &ctx, visited);
    outCount = ctx.written;
    return st;
}

storage::StorageResult LearningDataRepository::queryPumpOffObservations(
    sensors::SensorType sensorType, uint32_t calibrationRevision, bool excludeSimulated,
    size_t offset, size_t maxResults, storage::PersistedConsumptionObservation* outBuf,
    size_t& outCount) const {
    outCount = 0U;
    if (outBuf == nullptr || maxResults == 0U) {
        return storage::StorageResult::INVALID_DATA;
    }

    struct Ctx {
        sensors::SensorType stype;
        uint32_t            calRev;
        bool                excludeSim;
        size_t              offset;
        size_t              maxResults;
        storage::PersistedConsumptionObservation* out;
        size_t              matched;
        size_t              written;
    };
    Ctx ctx{sensorType, calibrationRevision, excludeSimulated, offset, maxResults, outBuf, 0U, 0U};
    size_t visited = 0U;
    const storage::StorageResult st = obsLog_.iterateAll(
        [](const storage::HistoricalRecordEnvelope& env, void* u) -> bool {
            Ctx* c = static_cast<Ctx*>(u);
            if (c->excludeSim && env.dataQuality == storage::DataQuality::SIMULATED) {
                return true;
            }
            if (c->calRev != 0U && env.calibrationRevision != c->calRev) {
                return true;
            }
            storage::PersistedConsumptionObservation o{};
            if (storage::PersistedConsumptionObservation::decode(env.payload, env.payloadLength, o) !=
                storage::StorageResult::SUCCESS) {
                return true;
            }
            if (c->stype != sensors::SensorType::NONE && o.sensorType != c->stype) {
                return true;
            }
            if (c->matched >= c->offset && c->written < c->maxResults) {
                c->out[c->written++] = o;
            }
            ++c->matched;
            return c->written < c->maxResults;
        },
        &ctx, visited);
    outCount = ctx.written;
    return st;
}

storage::StorageResult LearningDataRepository::getDataQualitySummary(
    DataQualitySummary& outSummary) const {
    outSummary     = DataQualitySummary{};
    size_t visited = 0U;

    sessionLog_.iterateAll(
        [](const storage::HistoricalRecordEnvelope& env, void* u) -> bool {
            DataQualitySummary* s = static_cast<DataQualitySummary*>(u);
            ++s->totalSessions;
            switch (env.dataQuality) {
                case storage::DataQuality::VALID:
                    ++s->validSessions;
                    break;
                case storage::DataQuality::DEGRADED:
                    ++s->degradedSessions;
                    break;
                case storage::DataQuality::INCOMPLETE:
                    ++s->incompleteSessions;
                    break;
                case storage::DataQuality::INVALID:
                    ++s->invalidSessions;
                    break;
                case storage::DataQuality::SIMULATED:
                    ++s->simulatedSessions;
                    break;
            }
            storage::PersistedPumpSession ps{};
            if (storage::PersistedPumpSession::decode(env.payload, env.payloadLength, ps) ==
                storage::StorageResult::SUCCESS) {
                if (ps.timingLearningEligible) {
                    ++s->timingEligibleSessions;
                }
                if (ps.volumetricLearningEligible) {
                    ++s->volumetricEligibleSessions;
                }
            }
            return true;
        },
        &outSummary, visited);

    outSummary.validFloatTransitions    = floatLog_.getValidRecordCount();
    outSummary.validLevelObservations   = levelLog_.getValidRecordCount();
    outSummary.validPumpOffObservations = obsLog_.getValidRecordCount();
    return storage::StorageResult::SUCCESS;
}

}  // namespace learning
}  // namespace tankview
