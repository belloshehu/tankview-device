#ifndef TANKVIEW_ONLINE_STATISTICS_H
#define TANKVIEW_ONLINE_STATISTICS_H

#include <stddef.h>
#include <stdint.h>

#include "app_config.h"

namespace tankview {
namespace prediction {

// Bounded, deterministic online statistical accumulator (zero dynamic allocation).
// Combines:
//   - Welford online mean & variance
//   - Recency-weighted EWMA (configurable alpha)
//   - Fixed-capacity rolling window for robust median & MAD outlier detection
//   - Consecutive-shift drift detector distinguishing isolated outliers from real regime shifts
class OnlineStatistics {
public:
    OnlineStatistics(float ewmaAlpha = app_config::PRED_DEFAULT_EWMA_ALPHA,
                     float outlierMadFactor = app_config::PRED_OUTLIER_MAD_MULTIPLIER);

    void reset();

    // Returns true if sample was accepted into the primary model, false if rejected as outlier.
    // Sustained shifts (3+ consecutive same-direction anomalies) trigger driftDetected_ and
    // adapt cleanly rather than permanently ignoring a real physical change.
    bool update(float value, bool& outWasOutlier);

    bool isOutlier(float value) const;

    uint32_t count() const { return count_; }
    float effectiveCount() const { return effectiveCount_; }
    float mean() const { return mean_; }
    float ewma() const { return ewma_; }
    float minVal() const { return (count_ > 0U) ? minVal_ : 0.0f; }
    float maxVal() const { return (count_ > 0U) ? maxVal_ : 0.0f; }
    float variance() const;
    float stddev() const;
    float median() const;
    float mad() const;  // Median Absolute Deviation

    // Simple OLS linear slope over rolling window (units per sample index) for drift/degradation
    float recentSlope() const;

    uint32_t outlierCount() const { return outlierCount_; }
    bool isDriftDetected() const { return driftDetected_; }
    void clearDriftFlag() { driftDetected_ = false; }

    // Serialization accessors for portable ModelPersistenceService
    float getAlpha() const { return alpha_; }
    float getM2() const { return m2_; }
    size_t windowCount() const { return windowCount_; }
    float windowValue(size_t idx) const {
        return (idx < windowCount_) ? window_[idx] : 0.0f;
    }
    void restoreState(uint32_t cnt, float effCnt, float meanV, float m2V, float ewmaV,
                      float minV, float maxV, uint32_t outliers, const float* winVals,
                      size_t winCnt);

private:
    void pushWindow(float value);
    void applyAcceptedSample(float value);

    float    alpha_;
    float    outlierMadFactor_;
    uint32_t count_;
    float    effectiveCount_;
    float    mean_;
    float    m2_;
    float    ewma_;
    float    minVal_;
    float    maxVal_;
    uint32_t outlierCount_;

    float    window_[app_config::PRED_ROLLING_WINDOW_SIZE];
    size_t   windowHead_;
    size_t   windowCount_;

    int8_t   consecutiveShiftSign_;
    uint8_t  consecutiveShiftCount_;
    bool     driftDetected_;
};

}  // namespace prediction
}  // namespace tankview

#endif  // TANKVIEW_ONLINE_STATISTICS_H
