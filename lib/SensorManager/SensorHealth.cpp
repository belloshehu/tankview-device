#include "SensorHealth.h"

namespace tankview {
namespace sensors {

SensorHealthTracker::SensorHealthTracker()
    : thresholds_{app_config::SENSOR_FAULT_CONFIRM_DEFAULT,
                  app_config::SENSOR_RECOVERY_CONFIRM_DEFAULT,
                  app_config::SENSOR_DEFAULT_STALE_MS,
                  2U},
      metrics_{},
      discrepancyActive_(false) {
    reset(SensorHealthState::UNCONFIGURED);
}

void SensorHealthTracker::configure(const SensorHealthThresholds& thresholds) {
    thresholds_ = thresholds;
    if (thresholds_.faultConfirmFailures < 1U) {
        thresholds_.faultConfirmFailures = 1U;
    }
    if (thresholds_.recoveryConfirmSuccesses < 1U) {
        thresholds_.recoveryConfirmSuccesses = 1U;
    }
    if (thresholds_.staleTimeoutMs < 200U) {
        thresholds_.staleTimeoutMs = 200U;
    }
}

void SensorHealthTracker::reset(SensorHealthState initialState) {
    metrics_                  = SensorHealthMetrics{};
    metrics_.state            = initialState;
    metrics_.lastFault        = (initialState == SensorHealthState::UNCONFIGURED)
                                    ? SensorFaultCode::NOT_CONFIGURED
                                    : SensorFaultCode::NONE;
    metrics_.faultConfirmed   = false;
    metrics_.calibrationValid = false;
    discrepancyActive_        = false;
}

void SensorHealthTracker::setInitializing() {
    metrics_.state     = SensorHealthState::INITIALIZING;
    metrics_.lastFault = SensorFaultCode::NONE;
}

void SensorHealthTracker::setCalibrationStatus(CalibrationStatus status) {
    metrics_.calibrationValid = (status == CalibrationStatus::CALIBRATED);
    if (status == CalibrationStatus::UNCALIBRATED) {
        metrics_.state          = SensorHealthState::CALIBRATION_REQUIRED;
        metrics_.lastFault      = SensorFaultCode::CALIBRATION_MISSING;
        metrics_.faultConfirmed = false;
    } else if (status == CalibrationStatus::INVALID_CALIBRATION) {
        metrics_.state          = SensorHealthState::CALIBRATION_REQUIRED;
        metrics_.lastFault      = SensorFaultCode::CALIBRATION_INVALID;
        metrics_.faultConfirmed = true;
    } else if (status == CalibrationStatus::UNCONFIGURED) {
        metrics_.state          = SensorHealthState::UNCONFIGURED;
        metrics_.lastFault      = SensorFaultCode::NOT_CONFIGURED;
        metrics_.faultConfirmed = false;
    } else if (metrics_.state == SensorHealthState::CALIBRATION_REQUIRED) {
        metrics_.state          = SensorHealthState::INITIALIZING;
        metrics_.lastFault      = SensorFaultCode::NONE;
        metrics_.faultConfirmed = false;
    }
}

void SensorHealthTracker::setUnavailable(SensorFaultCode fault) {
    metrics_.state          = SensorHealthState::UNAVAILABLE;
    metrics_.lastFault      = fault;
    metrics_.faultConfirmed = true;
    metrics_.consecutiveSuccesses = 0U;
}

void SensorHealthTracker::recordSuccess(hal::TimeMs nowMs, bool stable, bool degraded,
                                        SensorFaultCode warningCode) {
    metrics_.lastUpdateMs        = nowMs;
    metrics_.lastSuccessMs       = nowMs;
    metrics_.measurementAgeMs    = 0U;
    metrics_.hasEverSucceeded    = true;
    metrics_.isStable            = stable;
    ++metrics_.successCount;
    ++metrics_.consecutiveSuccesses;
    metrics_.consecutiveFailures = 0U;

    if (!metrics_.calibrationValid) {
        metrics_.state = SensorHealthState::CALIBRATION_REQUIRED;
        return;
    }

    if (metrics_.state == SensorHealthState::FAULTY ||
        metrics_.state == SensorHealthState::UNAVAILABLE) {
        // Require sufficient consecutive valid readings before restoring to HEALTHY.
        if (metrics_.consecutiveSuccesses >= thresholds_.recoveryConfirmSuccesses) {
            metrics_.state          = degraded ? SensorHealthState::DEGRADED
                                               : SensorHealthState::HEALTHY;
            metrics_.lastFault      = degraded ? warningCode : SensorFaultCode::NONE;
            metrics_.faultConfirmed = false;
            ++metrics_.recoveryCount;
        }
        return;
    }

    if (discrepancyActive_) {
        metrics_.state          = SensorHealthState::SUSPECT;
        metrics_.lastFault      = SensorFaultCode::DISCREPANCY_DETECTED;
        metrics_.faultConfirmed = false;
        return;
    }

    if (degraded) {
        metrics_.state          = SensorHealthState::DEGRADED;
        metrics_.lastFault      = warningCode;
        metrics_.faultConfirmed = false;
    } else {
        metrics_.state          = SensorHealthState::HEALTHY;
        metrics_.lastFault      = SensorFaultCode::NONE;
        metrics_.faultConfirmed = false;
    }
}

void SensorHealthTracker::recordFailure(hal::TimeMs nowMs, SensorFaultCode fault,
                                        bool isCommError, bool immediateConfirm) {
    metrics_.lastUpdateMs         = nowMs;
    metrics_.lastFault            = fault;
    metrics_.consecutiveSuccesses = 0U;
    ++metrics_.failureCount;
    ++metrics_.consecutiveFailures;
    if (isCommError) {
        ++metrics_.commErrorCount;
    }

    if (metrics_.hasEverSucceeded) {
        metrics_.measurementAgeMs = nowMs - metrics_.lastSuccessMs;
    }

    if (immediateConfirm || metrics_.consecutiveFailures >= thresholds_.faultConfirmFailures) {
        metrics_.state          = isCommError ? SensorHealthState::UNAVAILABLE
                                              : SensorHealthState::FAULTY;
        metrics_.faultConfirmed = true;
    } else if (metrics_.state == SensorHealthState::HEALTHY ||
               metrics_.state == SensorHealthState::INITIALIZING) {
        // Transient failure: degrade first instead of immediately latching FAULTY.
        metrics_.state          = SensorHealthState::DEGRADED;
        metrics_.faultConfirmed = false;
    }
}

void SensorHealthTracker::recordSuspect(hal::TimeMs nowMs, SensorFaultCode suspectFault) {
    metrics_.lastUpdateMs = nowMs;
    if (metrics_.state == SensorHealthState::HEALTHY ||
        metrics_.state == SensorHealthState::DEGRADED) {
        metrics_.state          = SensorHealthState::SUSPECT;
        metrics_.lastFault      = suspectFault;
        metrics_.faultConfirmed = false;
    }
}

void SensorHealthTracker::recordDiscrepancy(hal::TimeMs nowMs) {
    discrepancyActive_    = true;
    metrics_.lastUpdateMs = nowMs;
    ++metrics_.discrepancyCount;
    if (metrics_.state == SensorHealthState::HEALTHY ||
        metrics_.state == SensorHealthState::DEGRADED) {
        metrics_.state          = SensorHealthState::SUSPECT;
        metrics_.lastFault      = SensorFaultCode::DISCREPANCY_DETECTED;
        metrics_.faultConfirmed = false;
    }
}

void SensorHealthTracker::clearDiscrepancy() {
    discrepancyActive_ = false;
    if (metrics_.state == SensorHealthState::SUSPECT &&
        metrics_.lastFault == SensorFaultCode::DISCREPANCY_DETECTED) {
        metrics_.state     = SensorHealthState::HEALTHY;
        metrics_.lastFault = SensorFaultCode::NONE;
    }
}

bool SensorHealthTracker::evaluateFreshness(hal::TimeMs nowMs) {
    if (!metrics_.hasEverSucceeded) {
        return false;
    }
    metrics_.measurementAgeMs = nowMs - metrics_.lastSuccessMs;
    if (metrics_.measurementAgeMs > thresholds_.staleTimeoutMs) {
        if (metrics_.state == SensorHealthState::HEALTHY ||
            metrics_.state == SensorHealthState::DEGRADED ||
            metrics_.state == SensorHealthState::SUSPECT) {
            metrics_.state          = SensorHealthState::STALE;
            metrics_.lastFault      = SensorFaultCode::STALE_MEASUREMENT;
            metrics_.faultConfirmed = true;
            return true;
        }
    }
    return false;
}

bool SensorHealthTracker::isTrusted() const {
    return metrics_.calibrationValid &&
           (metrics_.state == SensorHealthState::HEALTHY ||
            metrics_.state == SensorHealthState::DEGRADED);
}

}  // namespace sensors
}  // namespace tankview
