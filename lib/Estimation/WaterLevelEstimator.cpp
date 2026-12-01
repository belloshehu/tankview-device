#include "WaterLevelEstimator.h"

#include <math.h>

namespace tankview {
namespace prediction {

WaterLevelEstimator::WaterLevelEstimator()
    : hasAnchor_(false),
      anchorIsFloatOnly_(true),
      anchorHasVolume_(false),
      anchorLevelPct_(0.0f),
      anchorVolumeLiters_(0.0f),
      tankCapacityLiters_(0.0f),
      anchorUncertaintyPct_(0.0f),
      lastAnchorMs_(0U),
      lastStepMs_(0U),
      estimate_{} {
    reset();
}

void WaterLevelEstimator::reset() {
    hasAnchor_            = false;
    anchorIsFloatOnly_    = true;
    anchorHasVolume_      = false;
    anchorLevelPct_       = 0.0f;
    anchorVolumeLiters_   = 0.0f;
    tankCapacityLiters_   = 0.0f;
    anchorUncertaintyPct_ = 0.0f;
    lastAnchorMs_         = 0U;
    lastStepMs_           = 0U;
    estimate_             = WaterLevelEstimate{};
    estimate_.source      = EstimationSource::UNKNOWN;
}

void WaterLevelEstimator::invalidateAfterPowerOutage() {
    reset();
    estimate_.unknownDueToExcessiveUncertainty = true;
}

ReconciliationResult WaterLevelEstimator::anchorOrReconcileMeasured(
    float measuredLevelPct, bool hasVolume, float measuredVolumeLiters, float tankCapacityLiters,
    float sensorUncertaintyPct, bool isFloatOnly, hal::TimeMs nowMs) {
    ReconciliationResult res{};

    // If we were actively estimating before sensor recovery, compute honest residual first
    if (!isFloatOnly && estimate_.available &&
        estimate_.source == EstimationSource::ESTIMATED_WATER_BALANCE &&
        estimate_.levelPctAvailable) {
        res.reconciled       = true;
        res.levelResidualPct = measuredLevelPct - estimate_.estimatedLevelPct;
        if (hasVolume && estimate_.volumeAvailable) {
            res.volumeResidualLiters = measuredVolumeLiters - estimate_.estimatedVolumeLiters;
        }
        res.withinPredictedBounds = (measuredLevelPct >= estimate_.lowerLevelPct &&
                                     measuredLevelPct <= estimate_.upperLevelPct);
        res.retrainingSuggested   = (fabsf(res.levelResidualPct) > 15.0f);
    }

    hasAnchor_            = true;
    anchorIsFloatOnly_    = isFloatOnly;
    anchorHasVolume_      = (!isFloatOnly && hasVolume && tankCapacityLiters > 1.0f);
    anchorLevelPct_       = measuredLevelPct;
    anchorVolumeLiters_   = anchorHasVolume_ ? measuredVolumeLiters : 0.0f;
    tankCapacityLiters_   = (tankCapacityLiters > 1.0f) ? tankCapacityLiters : 0.0f;
    anchorUncertaintyPct_ = fmaxf(1.0f, sensorUncertaintyPct);
    lastAnchorMs_         = nowMs;
    lastStepMs_           = nowMs;

    estimate_ = WaterLevelEstimate{};
    if (isFloatOnly) {
        // Float-only: never fabricate percentage water levels
        estimate_.available           = false;
        estimate_.levelPctAvailable   = false;
        estimate_.volumeAvailable     = false;
        estimate_.floatCycleStateOnly = true;
        estimate_.source              = EstimationSource::ESTIMATED_FLOAT_CYCLE;
        return res;
    }

    estimate_.available               = true;
    estimate_.levelPctAvailable       = true;
    estimate_.volumeAvailable         = anchorHasVolume_;
    estimate_.source                  = EstimationSource::MEASURED;
    estimate_.estimatedLevelPct       = measuredLevelPct;
    estimate_.lowerLevelPct           = fmaxf(0.0f, measuredLevelPct - anchorUncertaintyPct_);
    estimate_.upperLevelPct           = fminf(100.0f, measuredLevelPct + anchorUncertaintyPct_);
    estimate_.uncertaintyHalfWidthPct = anchorUncertaintyPct_;
    if (anchorHasVolume_) {
        const float uncL                = (anchorUncertaintyPct_ / 100.0f) * tankCapacityLiters_;
        estimate_.estimatedVolumeLiters = measuredVolumeLiters;
        estimate_.lowerVolumeLiters     = fmaxf(0.0f, measuredVolumeLiters - uncL);
        estimate_.upperVolumeLiters     = fminf(tankCapacityLiters_, measuredVolumeLiters + uncL);
    }
    estimate_.estimateAgeSec = 0U;
    return res;
}

void WaterLevelEstimator::stepEstimate(hal::TimeMs nowMs, bool pumpCommandedOn,
                                       bool pumpVerifiedRunning, bool hasFillRate,
                                       float fillRateLpm, float fillRateLowerLpm,
                                       float fillRateUpperLpm, bool hasDepletionRate,
                                       float depletionLph, float depletionLowerLph,
                                       float depletionUpperLph, uint32_t modelRevision,
                                       bool unexpectedCondition) {
    if (!hasAnchor_) {
        estimate_        = WaterLevelEstimate{};
        estimate_.source = EstimationSource::UNKNOWN;
        return;
    }

    if (anchorIsFloatOnly_) {
        estimate_.available           = false;
        estimate_.levelPctAvailable   = false;
        estimate_.volumeAvailable     = false;
        estimate_.floatCycleStateOnly = true;
        estimate_.source              = EstimationSource::ESTIMATED_FLOAT_CYCLE;
        estimate_.estimateAgeSec      = (nowMs - lastAnchorMs_) / 1000UL;
        estimate_.modelRevision       = modelRevision;
        return;
    }

    if (!anchorHasVolume_ || tankCapacityLiters_ <= 1.0f) {
        estimate_.available                        = false;
        estimate_.source                           = EstimationSource::UNKNOWN;
        estimate_.unknownDueToExcessiveUncertainty = true;
        return;
    }

    const hal::TimeMs dtMs  = nowMs - lastStepMs_;
    const float dtSec       = static_cast<float>(dtMs) / 1000.0f;
    const uint32_t ageSec   = (nowMs - lastAnchorMs_) / 1000UL;
    lastStepMs_             = nowMs;

    estimate_.source                  = EstimationSource::ESTIMATED_WATER_BALANCE;
    estimate_.estimateAgeSec          = ageSec;
    estimate_.modelRevision           = modelRevision;
    estimate_.pumpOperationUnverified = (pumpCommandedOn && !pumpVerifiedRunning);

    if (ageSec > app_config::PRED_MAX_ESTIMATE_AGE_SEC) {
        estimate_.available                        = false;
        estimate_.levelPctAvailable                = false;
        estimate_.volumeAvailable                  = false;
        estimate_.source                           = EstimationSource::UNKNOWN;
        estimate_.unknownDueToExcessiveUncertainty = true;
        return;
    }

    // Water-balance incremental integration:
    // V_est(t+dt) = V_est(t) + Q_in * dt - Q_out * dt
    float dVolNom = 0.0f;
    float dVolMin = 0.0f;
    float dVolMax = 0.0f;

    if (pumpCommandedOn) {
        if (hasFillRate && fillRateLpm > 0.0f) {
            const float dtMin = dtSec / 60.0f;
            dVolNom += fillRateLpm * dtMin;
            // If physical pump feedback is unverified, lower bound must account for possible non-fill!
            dVolMin += pumpVerifiedRunning ? (fillRateLowerLpm * dtMin) : 0.0f;
            dVolMax += fillRateUpperLpm * dtMin;
        } else {
            // Pump ON without fill rate model -> uncertainty grows rapidly
            dVolMax += 0.02f * tankCapacityLiters_ * (dtSec / 60.0f);
        }
    }

    if (hasDepletionRate && depletionLph >= 0.0f) {
        const float dtHr = dtSec / 3600.0f;
        dVolNom -= depletionLph * dtHr;
        dVolMin -= depletionUpperLph * dtHr;
        dVolMax -= depletionLowerLph * dtHr;
    } else {
        // Unknown outflow widens uncertainty bounds conservatively
        const float unknownDriftL = 0.015f * tankCapacityLiters_ * (dtSec / 3600.0f);
        dVolMin -= unknownDriftL;
        dVolMax += unknownDriftL * 0.5f;
    }

    // Time-dependent drift growth + penalty for unexpected conditions
    const float ageDriftL =
        tankCapacityLiters_ * (unexpectedCondition ? 0.06f : 0.015f) * (dtSec / 3600.0f);

    const float rawNom = estimate_.estimatedVolumeLiters + dVolNom;
    const float rawLo  = estimate_.lowerVolumeLiters + dVolMin - ageDriftL;
    const float rawHi  = estimate_.upperVolumeLiters + dVolMax + ageDriftL;

    // Do NOT silently clamp an impossible estimate and present it as reliable (Section 17)
    if (rawNom < -0.15f * tankCapacityLiters_ || rawNom > 1.15f * tankCapacityLiters_) {
        estimate_.available                        = false;
        estimate_.levelPctAvailable                = false;
        estimate_.volumeAvailable                  = false;
        estimate_.source                           = EstimationSource::UNKNOWN;
        estimate_.unknownDueToExcessiveUncertainty = true;
        return;
    }

    const float clampedNom = fmaxf(0.0f, fminf(tankCapacityLiters_, rawNom));
    const float clampedLo  = fmaxf(0.0f, fminf(clampedNom, rawLo));
    const float clampedHi  = fminf(tankCapacityLiters_, fmaxf(clampedNom, rawHi));

    const float pctNom   = (clampedNom / tankCapacityLiters_) * 100.0f;
    const float pctLo    = (clampedLo / tankCapacityLiters_) * 100.0f;
    const float pctHi    = (clampedHi / tankCapacityLiters_) * 100.0f;
    const float bandPct  = pctHi - pctLo;

    // If total uncertainty band exceeds 40% (half-width > 20%), transition honestly to UNKNOWN
    if (bandPct > 40.0f) {
        estimate_.available                        = false;
        estimate_.levelPctAvailable                = false;
        estimate_.volumeAvailable                  = false;
        estimate_.source                           = EstimationSource::UNKNOWN;
        estimate_.uncertaintyHalfWidthPct          = 0.5f * bandPct;
        estimate_.unknownDueToExcessiveUncertainty = true;
        return;
    }

    estimate_.available                        = true;
    estimate_.levelPctAvailable                = true;
    estimate_.volumeAvailable                  = true;
    estimate_.estimatedVolumeLiters            = clampedNom;
    estimate_.lowerVolumeLiters                = clampedLo;
    estimate_.upperVolumeLiters                = clampedHi;
    estimate_.estimatedLevelPct                = pctNom;
    estimate_.lowerLevelPct                    = pctLo;
    estimate_.upperLevelPct                    = pctHi;
    estimate_.uncertaintyHalfWidthPct          = 0.5f * bandPct;
    estimate_.unknownDueToExcessiveUncertainty = false;
}

}  // namespace prediction
}  // namespace tankview
