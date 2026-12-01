#include "HistoricalAggregator.h"

#include "HistoricalPayloads.h"

namespace tankview {
namespace stats {

namespace {
bool isCalendarMode(AggregationWindowMode mode) {
    return mode == AggregationWindowMode::CALENDAR_DAILY ||
           mode == AggregationWindowMode::CALENDAR_WEEKLY ||
           mode == AggregationWindowMode::CALENDAR_MONTHLY;
}

uint64_t calendarWindowSeconds(AggregationWindowMode mode) {
    switch (mode) {
        case AggregationWindowMode::CALENDAR_DAILY:
            return 86400ULL;
        case AggregationWindowMode::CALENDAR_WEEKLY:
            return 86400ULL * 7ULL;
        case AggregationWindowMode::CALENDAR_MONTHLY:
            return 86400ULL * 30ULL;
        default:
            return 0ULL;
    }
}
}  // namespace

storage::StorageResult HistoricalAggregator::compute(AggregationWindowMode mode,
                                                     const timesvc::TimeService& timeSvc,
                                                     const storage::HistoricalLogFile& sessionLog,
                                                     const storage::HistoricalLogFile& levelLog,
                                                     const storage::HistoricalLogFile& faultLog,
                                                     HistoricalAggregateSummary& outSummary,
                                                     uint32_t targetBootId) {
    outSummary            = HistoricalAggregateSummary{};
    outSummary.windowMode = mode;

    // Never invent calendar-based statistics when valid wall-clock time is unavailable!
    if (isCalendarMode(mode) && !timeSvc.hasValidWallClock()) {
        outSummary.calendarWindowValid = false;
        return storage::StorageResult::INVALID_DATA;
    }

    const timesvc::TimeStampRecord nowTs = timeSvc.now();
    const uint64_t windowSec             = calendarWindowSeconds(mode);
    const uint64_t cutoffEpoch =
        (isCalendarMode(mode) && nowTs.wallClockEpochSec >= windowSec)
            ? (nowTs.wallClockEpochSec - windowSec)
            : 0ULL;
    outSummary.calendarWindowValid = isCalendarMode(mode);

    auto matchesWindow = [&](const storage::HistoricalRecordEnvelope& env) -> bool {
        if (env.dataQuality == storage::DataQuality::SIMULATED) {
            return false;
        }
        if (mode == AggregationWindowMode::BOOT_RELATIVE) {
            const uint32_t bootFilter = (targetBootId == 0U) ? timeSvc.getBootId() : targetBootId;
            return env.bootId == bootFilter;
        }
        if (isCalendarMode(mode)) {
            return env.timeValidity == timesvc::TimeValidity::VALID_SYNCED &&
                   env.wallClockEpochSec >= cutoffEpoch;
        }
        return true;  // SESSION_BASED spans available valid sessions
    };

    struct AggCtx {
        HistoricalAggregateSummary* sum;
        bool                        hasVol;
        float                       volAccum;
        uint32_t                    knownDurCount;
        bool (*filterFn)(const storage::HistoricalRecordEnvelope&, void*);
        void* filterCtx;
    };

    struct FilterState {
        AggregationWindowMode mode;
        uint32_t              bootFilter;
        uint64_t              cutoffEpoch;
    };
    FilterState fstate{mode, (targetBootId == 0U) ? timeSvc.getBootId() : targetBootId,
                       cutoffEpoch};
    (void)matchesWindow;

    auto filterCheck = [](const storage::HistoricalRecordEnvelope& env, void* u) -> bool {
        const FilterState* fs = static_cast<const FilterState*>(u);
        if (env.dataQuality == storage::DataQuality::SIMULATED) {
            return false;
        }
        if (fs->mode == AggregationWindowMode::BOOT_RELATIVE) {
            return env.bootId == fs->bootFilter;
        }
        if (isCalendarMode(fs->mode)) {
            return env.timeValidity == timesvc::TimeValidity::VALID_SYNCED &&
                   env.wallClockEpochSec >= fs->cutoffEpoch;
        }
        return true;
    };

    AggCtx actx{&outSummary, false, 0.0f, 0U, filterCheck, &fstate};

    // 1. Stream sessions
    size_t visited = 0U;
    sessionLog.iterateAll(
        [](const storage::HistoricalRecordEnvelope& env, void* u) -> bool {
            AggCtx* c = static_cast<AggCtx*>(u);
            if (!c->filterFn(env, c->filterCtx)) {
                return true;
            }
            storage::PersistedPumpSession s{};
            if (storage::PersistedPumpSession::decode(env.payload, env.payloadLength, s) !=
                storage::StorageResult::SUCCESS) {
                return true;
            }
            ++c->sum->sessionCount;
            if (s.normalCompletion && !s.interrupted) {
                ++c->sum->normalSessionCount;
            } else {
                ++c->sum->abnormalSessionCount;
            }
            if (s.durationKnown) {
                c->sum->totalPumpingDurationSec += s.monotonicDurationSec;
                ++c->knownDurCount;
                if (s.monotonicDurationSec > c->sum->maxDurationSec) {
                    c->sum->maxDurationSec = s.monotonicDurationSec;
                }
                if (c->sum->minDurationSec == 0U || s.monotonicDurationSec < c->sum->minDurationSec) {
                    c->sum->minDurationSec = s.monotonicDurationSec;
                }
            }
            if (s.estimatedVolumeDeltaLiters.hasValue()) {
                c->hasVol = true;
                c->volAccum += s.estimatedVolumeDeltaLiters.value;
            }
            return true;
        },
        &actx, visited);

    if (actx.knownDurCount > 0U) {
        outSummary.averagePumpingDurationSec =
            static_cast<uint32_t>(outSummary.totalPumpingDurationSec / actx.knownDurCount);
    }
    if (actx.hasVol) {
        outSummary.observedNetVolumeDeltaLiters = OptionalFloat::some(actx.volAccum);
    }

    // 2. Stream water-level measurements
    levelLog.iterateAll(
        [](const storage::HistoricalRecordEnvelope& env, void* u) -> bool {
            AggCtx* c = static_cast<AggCtx*>(u);
            if (!c->filterFn(env, c->filterCtx)) {
                return true;
            }
            storage::PersistedWaterLevelRecord w{};
            if (storage::PersistedWaterLevelRecord::decode(env.payload, env.payloadLength, w) !=
                storage::StorageResult::SUCCESS) {
                return true;
            }
            if (w.measurementValid) {
                ++c->sum->validMeasurementCount;
                if (w.waterLevelPct.hasValue()) {
                    const float p = w.waterLevelPct.value;
                    if (!c->sum->minWaterLevelPct.hasValue() || p < c->sum->minWaterLevelPct.value) {
                        c->sum->minWaterLevelPct = OptionalFloat::some(p);
                    }
                    if (!c->sum->maxWaterLevelPct.hasValue() || p > c->sum->maxWaterLevelPct.value) {
                        c->sum->maxWaterLevelPct = OptionalFloat::some(p);
                    }
                }
            }
            return true;
        },
        &actx, visited);

    // 3. Stream faults
    faultLog.iterateAll(
        [](const storage::HistoricalRecordEnvelope& env, void* u) -> bool {
            AggCtx* c = static_cast<AggCtx*>(u);
            if (!c->filterFn(env, c->filterCtx)) {
                return true;
            }
            ++c->sum->faultOccurrenceCount;
            return true;
        },
        &actx, visited);

    return storage::StorageResult::SUCCESS;
}

}  // namespace stats
}  // namespace tankview
