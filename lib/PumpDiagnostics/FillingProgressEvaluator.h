#ifndef TANKVIEW_FILLING_PROGRESS_EVALUATOR_H
#define TANKVIEW_FILLING_PROGRESS_EVALUATOR_H

#include <stdint.h>

#include "FaultCode.h"
#include "FaultTypes.h"
#include "HalTypes.h"
#include "SensorMeasurement.h"
#include "app_config.h"

namespace tankview {
namespace diagnostics {

struct FillingProgressConfig {
    bool     enabled;
    uint32_t startupGracePeriodSec;
    uint32_t observationWindowSec;
    float    minExpectedRisePct;
    uint32_t reedStepTimeoutSec;
    float    unexpectedDropThresholdPct;

    static FillingProgressConfig createDefault() {
        return {true,
                app_config::FILL_DEFAULT_GRACE_SEC,
                app_config::FILL_DEFAULT_WINDOW_SEC,
                app_config::FILL_DEFAULT_MIN_RISE_PCT,
                app_config::FILL_DEFAULT_REED_STEP_SEC,
                app_config::FILL_DEFAULT_UNEXPECTED_DROP_PCT};
    }
};

struct FillingProgressResult {
    bool                   abnormalDetected;
    fault::FaultCode       faultCode;
    fault::FaultConfidence confidence;
    float                  observedDeltaPct;
    uint32_t               elapsedSec;
    const char*            note;

    static FillingProgressResult makeOk(float deltaPct = 0.0f, uint32_t elapsedSec = 0U) {
        return {false, fault::FaultCode::NONE, fault::FaultConfidence::SUSPECTED, deltaPct,
                elapsedSec, "ok"};
    }
};

// Resolution- and uncertainty-aware abnormal filling progress evaluator (Phase 5 Section 12).
// - Uses grace period & observation window for continuous pressure sensors.
// - Respects discrete step intervals & step timeout for resistive reed ladders.
// - Never invents continuous slope for float-only installations (uses bounded runtime instead).
// - Never mislabels insufficient filling progress as confirmed dry running.
class FillingProgressEvaluator {
public:
    FillingProgressEvaluator();

    void configure(const FillingProgressConfig& cfg) { config_ = cfg; }
    const FillingProgressConfig& getConfig() const { return config_; }
    void reset();

    FillingProgressResult evaluate(bool pumpRunning, hal::TimeMs nowMs,
                                   const sensors::SensorMeasurement& measurement,
                                   uint32_t maxPermittedRuntimeSec);

    bool isTracking() const { return tracking_; }
    float getBaselineLevelPct() const { return baselineLevelPct_; }

private:
    void captureBaseline(const sensors::SensorMeasurement& m, hal::TimeMs nowMs);

    FillingProgressConfig config_;
    bool                  tracking_;
    bool                  hasBaseline_;
    bool                  graceCompleted_;
    hal::TimeMs           runStartMs_;
    hal::TimeMs           windowStartMs_;
    float                 baselineLevelPct_;
    float                 baselineUncertaintyPct_;
    float                 maxObservedLevelPct_;
};

}  // namespace diagnostics
}  // namespace tankview

#endif  // TANKVIEW_FILLING_PROGRESS_EVALUATOR_H
