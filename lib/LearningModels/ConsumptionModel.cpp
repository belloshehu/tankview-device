#include "ConsumptionModel.h"

#include <math.h>
#include <string.h>

namespace tankview {
namespace prediction {

float TimeBucketSummary::stddev() const {
    if (sampleCount < 2U || m2 <= 0.0f) {
        return 0.0f;
    }
    return sqrtf(m2 / static_cast<float>(sampleCount - 1U));
}

void TimeBucketSummary::reset() {
    sampleCount       = 0U;
    ewmaLitersPerHour = 0.0f;
    meanLitersPerHour = 0.0f;
    m2                = 0.0f;
}

void TimeBucketSummary::update(float lph, float alpha) {
    ++sampleCount;
    if (sampleCount == 1U) {
        meanLitersPerHour = lph;
        ewmaLitersPerHour = lph;
        m2                = 0.0f;
    } else {
        const float d1 = lph - meanLitersPerHour;
        meanLitersPerHour += d1 / static_cast<float>(sampleCount);
        const float d2 = lph - meanLitersPerHour;
        m2 += d1 * d2;
        ewmaLitersPerHour = (alpha * lph) + ((1.0f - alpha) * ewmaLitersPerHour);
    }
}

ConsumptionModel::ConsumptionModel(uint16_t minObsForReady)
    : minObsForReady_(minObsForReady == 0U ? app_config::PRED_MIN_CONSUMPTION_OBS
                                           : minObsForReady),
      meta_{},
      // Wider MAD factor (8.0) accommodates natural 3-5x diurnal swings between peak & quiet hours
      generalLph_(app_config::PRED_DEFAULT_EWMA_ALPHA, 8.0f),
      generalPctPerHr_(app_config::PRED_DEFAULT_EWMA_ALPHA, 8.0f) {
    meta_.modelId    = 4U;
    meta_.modelType  = ModelType::CONSUMPTION;
    meta_.state      = ModelState::UNTRAINED;
    meta_.sensorType = sensors::SensorType::NONE;
    for (size_t d = 0U; d < kDayTypes; ++d) {
        for (size_t h = 0U; h < kHoursPerDay; ++h) {
            buckets_[d][h].reset();
        }
    }
}

void ConsumptionModel::configure(sensors::SensorType sensorType, uint32_t configRevision,
                                 uint32_t calibrationRevision, uint16_t minObsForReady) {
    minObsForReady_ =
        (minObsForReady == 0U) ? app_config::PRED_MIN_CONSUMPTION_OBS : minObsForReady;

    if (meta_.trainingSampleCount > 0U) {
        if (meta_.sensorType != sensorType) {
            invalidate(ModelInvalidationReason::SENSOR_TYPE_CHANGED);
        } else if (meta_.configRevision != 0U && configRevision != 0U &&
                   meta_.configRevision != configRevision) {
            invalidate(ModelInvalidationReason::TANK_CONFIG_CHANGED);
        } else if (meta_.calibrationRevision != 0U && calibrationRevision != 0U &&
                   meta_.calibrationRevision != calibrationRevision) {
            invalidate(ModelInvalidationReason::CALIBRATION_CHANGED);
        }
    }

    meta_.sensorType          = sensorType;
    meta_.configRevision      = configRevision;
    meta_.calibrationRevision = calibrationRevision;
}

void ConsumptionModel::reset(ModelInvalidationReason reason) {
    generalLph_.reset();
    generalPctPerHr_.reset();
    for (size_t d = 0U; d < kDayTypes; ++d) {
        for (size_t h = 0U; h < kHoursPerDay; ++h) {
            buckets_[d][h].reset();
        }
    }
    meta_.trainingSampleCount  = 0U;
    meta_.effectiveSampleCount = 0.0f;
    meta_.outlierCount         = 0U;
    meta_.abnormalCount        = 0U;
    meta_.lastTrainingMs       = 0U;
    meta_.modelAgeSec          = 0U;
    meta_.normalizedMaePct     = 0.0f;
    meta_.ready                = false;
    meta_.invalidationReason   = reason;
    meta_.state                = ModelState::UNTRAINED;
    ++meta_.modelRevision;
}

void ConsumptionModel::invalidate(ModelInvalidationReason reason) {
    reset(reason);
    meta_.state = ModelState::INVALIDATED;
}

bool ConsumptionModel::update(const ConsumptionObservationInput& obs, bool& outWasOutlier) {
    outWasOutlier = false;
    // Float-only observations without volumetric drop belong to FloatCycleModel, never fabricated here
    if (obs.observationDurationSec < 60UL ||
        (!obs.hasVolumeDropLiters && !obs.hasLevelDropPct)) {
        return false;
    }

    // Negative drop (level rose during pump-OFF) cannot be treated as consumption
    if ((obs.hasVolumeDropLiters && obs.observedNetVolumeDropLiters < 0.0f) ||
        (obs.hasLevelDropPct && obs.observedNetLevelDropPct < 0.0f)) {
        ++meta_.abnormalCount;
        outWasOutlier = true;
        return false;
    }

    const float hours = static_cast<float>(obs.observationDurationSec) / 3600.0f;
    bool updated      = false;

    if (obs.hasVolumeDropLiters) {
        const float lph = obs.observedNetVolumeDropLiters / hours;
        if (isfinite(lph) && lph >= 0.0f && lph <= 20000.0f) {
            if (generalLph_.update(lph, outWasOutlier)) {
                updated = true;
                if (obs.wallClockValid && obs.hourOfDay < kHoursPerDay) {
                    const uint8_t dt = obs.isWeekend ? 1U : 0U;
                    buckets_[dt][obs.hourOfDay].update(lph, app_config::PRED_DEFAULT_EWMA_ALPHA);
                }
            }
        }
    }

    if (obs.hasLevelDropPct) {
        const float pph = obs.observedNetLevelDropPct / hours;
        if (isfinite(pph) && pph >= 0.0f && pph <= 500.0f) {
            bool pctOut = false;
            if (generalPctPerHr_.update(pph, pctOut)) {
                updated = true;
            }
        }
    }

    if (!updated) {
        meta_.outlierCount = generalLph_.outlierCount() + generalPctPerHr_.outlierCount();
        return false;
    }

    if (meta_.trainingSampleCount == 0U) {
        meta_.sensorType          = obs.sensorType;
        meta_.configRevision      = obs.configRevision;
        meta_.calibrationRevision = obs.calibrationRevision;
    }

    meta_.trainingSampleCount =
        (generalLph_.count() >= generalPctPerHr_.count()) ? generalLph_.count()
                                                          : generalPctPerHr_.count();
    meta_.effectiveSampleCount = fmaxf(generalLph_.effectiveCount(),
                                       generalPctPerHr_.effectiveCount());
    meta_.outlierCount       = generalLph_.outlierCount() + generalPctPerHr_.outlierCount();
    meta_.lastTrainingMs     = obs.observedAtMs;
    meta_.modelAgeSec        = 0U;
    meta_.invalidationReason = ModelInvalidationReason::NONE;
    ++meta_.modelRevision;
    refreshState();
    return true;
}

NetDepletionEstimate ConsumptionModel::estimate(bool wallClockValid, uint8_t hourOfDay,
                                                bool isWeekend) const {
    NetDepletionEstimate est{};
    est.available                      = false;
    est.isVerifiedHouseholdConsumption = false;  // Observed net tank depletion != verified usage

    if (meta_.state == ModelState::INVALIDATED || meta_.state == ModelState::STATE_DISABLED ||
        meta_.trainingSampleCount == 0U) {
        return est;
    }

    if (generalLph_.count() > 0U) {
        float nom = (generalLph_.count() >= 3U)
                        ? (0.60f * generalLph_.ewma() + 0.40f * generalLph_.median())
                        : generalLph_.mean();
        float sd  = fmaxf(generalLph_.stddev(), nom * 0.15f);
        uint32_t samples = generalLph_.count();

        if (wallClockValid && hourOfDay < kHoursPerDay) {
            const TimeBucketSummary& b = buckets_[isWeekend ? 1U : 0U][hourOfDay];
            if (b.sampleCount >= kMinBucketSamples) {
                nom                    = b.ewmaLitersPerHour;
                sd                     = fmaxf(b.stddev(), nom * 0.15f);
                samples                = b.sampleCount;
                est.usedTimeOfDayBucket = true;
            }
        }

        est.available            = true;
        est.volumetricAvailable  = true;
        est.nominalLitersPerHour = nom;
        est.lowerLitersPerHour   = fmaxf(0.0f, nom - 1.5f * sd);
        est.upperLitersPerHour   = nom + 1.5f * sd;
        est.supportingSamples    = samples;

        // Daily estimate ONLY when wall-clock time is synchronized
        if (wallClockValid) {
            const uint8_t dt  = isWeekend ? 1U : 0U;
            float dailySum    = 0.0f;
            for (size_t h = 0U; h < kHoursPerDay; ++h) {
                const TimeBucketSummary& b = buckets_[dt][h];
                dailySum += (b.sampleCount >= kMinBucketSamples) ? b.ewmaLitersPerHour
                                                                 : generalLph_.ewma();
            }
            est.dailyEstimateAvailable           = true;
            est.estimatedDailyNetDepletionLiters = dailySum;
        }
    }

    if (generalPctPerHr_.count() > 0U) {
        est.available         = true;
        est.nominalPctPerHour = (generalPctPerHr_.count() >= 3U)
                                    ? (0.60f * generalPctPerHr_.ewma() +
                                       0.40f * generalPctPerHr_.median())
                                    : generalPctPerHr_.mean();
        if (est.supportingSamples == 0U) {
            est.supportingSamples = generalPctPerHr_.count();
        }
    }

    return est;
}

void ConsumptionModel::updateAgeAndError(hal::TimeMs nowMs, float normalizedMaePct) {
    if (meta_.lastTrainingMs != 0U && meta_.trainingSampleCount > 0U) {
        meta_.modelAgeSec = (nowMs - meta_.lastTrainingMs) / 1000UL;
    }
    meta_.normalizedMaePct = normalizedMaePct;
    refreshState();
}

void ConsumptionModel::refreshState() {
    if (meta_.state == ModelState::INVALIDATED || meta_.state == ModelState::STATE_DISABLED) {
        meta_.ready = false;
        return;
    }
    if (meta_.trainingSampleCount == 0U) {
        meta_.state = ModelState::UNTRAINED;
        meta_.ready = false;
        return;
    }
    if (meta_.modelAgeSec > app_config::PRED_MODEL_STALE_AGE_SEC) {
        meta_.state = ModelState::STALE;
        meta_.ready = false;
        return;
    }
    if (meta_.trainingSampleCount < minObsForReady_) {
        meta_.state = (meta_.trainingSampleCount >= 2U) ? ModelState::LEARNING
                                                        : ModelState::COLLECTING_DATA;
        meta_.ready = false;
        return;
    }
    if (meta_.normalizedMaePct > app_config::PRED_MAX_READY_NORM_MAE_PCT * 1.4f) {
        meta_.state = ModelState::DEGRADED;
        meta_.ready = false;
        return;
    }
    meta_.state = ModelState::READY;
    meta_.ready = true;
}

void ConsumptionModel::restoreFromPersistence(
    const ModelMetadata& meta, const OnlineStatistics& lphSt, const OnlineStatistics& pctSt,
    const TimeBucketSummary buckets[kDayTypes][kHoursPerDay]) {
    meta_            = meta;
    generalLph_      = lphSt;
    generalPctPerHr_ = pctSt;
    memcpy(buckets_, buckets, sizeof(buckets_));
    refreshState();
}

}  // namespace prediction
}  // namespace tankview
