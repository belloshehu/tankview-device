#include "OnlineStatistics.h"

#include <math.h>
#include <string.h>

namespace tankview {
namespace prediction {

namespace {

void insertionSort(float* arr, size_t n) {
    for (size_t i = 1U; i < n; ++i) {
        const float key = arr[i];
        size_t j        = i;
        while (j > 0U && arr[j - 1U] > key) {
            arr[j] = arr[j - 1U];
            --j;
        }
        arr[j] = key;
    }
}

float computeMedianSorted(const float* sorted, size_t n) {
    if (n == 0U) {
        return 0.0f;
    }
    if ((n & 1U) == 1U) {
        return sorted[n / 2U];
    }
    return 0.5f * (sorted[(n / 2U) - 1U] + sorted[n / 2U]);
}

}  // namespace

OnlineStatistics::OnlineStatistics(float ewmaAlpha, float outlierMadFactor)
    : alpha_(ewmaAlpha),
      outlierMadFactor_(outlierMadFactor),
      count_(0U),
      effectiveCount_(0.0f),
      mean_(0.0f),
      m2_(0.0f),
      ewma_(0.0f),
      minVal_(0.0f),
      maxVal_(0.0f),
      outlierCount_(0U),
      windowHead_(0U),
      windowCount_(0U),
      consecutiveShiftSign_(0),
      consecutiveShiftCount_(0U),
      driftDetected_(false) {
    if (alpha_ < 0.02f || alpha_ > 0.90f) {
        alpha_ = app_config::PRED_DEFAULT_EWMA_ALPHA;
    }
    if (outlierMadFactor_ < 1.5f) {
        outlierMadFactor_ = app_config::PRED_OUTLIER_MAD_MULTIPLIER;
    }
    memset(window_, 0, sizeof(window_));
}

void OnlineStatistics::reset() {
    count_                 = 0U;
    effectiveCount_        = 0.0f;
    mean_                  = 0.0f;
    m2_                    = 0.0f;
    ewma_                  = 0.0f;
    minVal_                = 0.0f;
    maxVal_                = 0.0f;
    outlierCount_          = 0U;
    windowHead_            = 0U;
    windowCount_           = 0U;
    consecutiveShiftSign_  = 0;
    consecutiveShiftCount_ = 0U;
    driftDetected_         = false;
    memset(window_, 0, sizeof(window_));
}

bool OnlineStatistics::isOutlier(float value) const {
    if (windowCount_ < 4U) {
        return false;
    }
    const float med  = median();
    const float m    = mad();
    const float diff = fabsf(value - med);

    // Protect against zero MAD on identical synthetic readings using relative floor (10% of median)
    float scale = m * 1.4826f;  // Consistency factor for normal distribution
    const float floorScale = fmaxf(fabsf(med) * 0.10f, 1e-3f);
    if (scale < floorScale) {
        scale = floorScale;
    }
    return diff > (outlierMadFactor_ * scale);
}

void OnlineStatistics::pushWindow(float value) {
    window_[windowHead_] = value;
    windowHead_          = (windowHead_ + 1U) % app_config::PRED_ROLLING_WINDOW_SIZE;
    if (windowCount_ < app_config::PRED_ROLLING_WINDOW_SIZE) {
        ++windowCount_;
    }
}

void OnlineStatistics::applyAcceptedSample(float value) {
    ++count_;
    if (count_ == 1U) {
        mean_           = value;
        m2_             = 0.0f;
        ewma_           = value;
        minVal_         = value;
        maxVal_         = value;
        effectiveCount_ = 1.0f;
    } else {
        const float delta = value - mean_;
        mean_ += delta / static_cast<float>(count_);
        const float delta2 = value - mean_;
        m2_ += delta * delta2;
        ewma_ = (alpha_ * value) + ((1.0f - alpha_) * ewma_);
        if (value < minVal_) {
            minVal_ = value;
        }
        if (value > maxVal_) {
            maxVal_ = value;
        }
        // Recency-weighted effective sample count capped at 1 / alpha
        effectiveCount_ = (effectiveCount_ * (1.0f - alpha_)) + 1.0f;
    }
    pushWindow(value);
}

bool OnlineStatistics::update(float value, bool& outWasOutlier) {
    outWasOutlier = false;
    if (!isfinite(value)) {
        outWasOutlier = true;
        return false;
    }

    if (isOutlier(value)) {
        const float med    = median();
        const int8_t sign  = (value >= med) ? 1 : -1;
        if (sign == consecutiveShiftSign_) {
            if (consecutiveShiftCount_ < 255U) {
                ++consecutiveShiftCount_;
            }
        } else {
            consecutiveShiftSign_  = sign;
            consecutiveShiftCount_ = 1U;
        }

        // Distinguish isolated outlier (< 3 consecutive) from sustained operating shift (>= 3)
        if (consecutiveShiftCount_ < 3U) {
            ++outlierCount_;
            outWasOutlier = true;
            return false;
        }

        // Sustained regime shift confirmed -> flag drift and adapt EWMA & rolling window
        driftDetected_         = true;
        consecutiveShiftCount_ = 0U;
        consecutiveShiftSign_  = 0;
        applyAcceptedSample(value);
        // Accelerate EWMA slightly on confirmed regime shift while remaining bounded
        ewma_ = (0.45f * value) + (0.55f * ewma_);
        return true;
    }

    consecutiveShiftCount_ = 0U;
    consecutiveShiftSign_  = 0;
    applyAcceptedSample(value);
    return true;
}

float OnlineStatistics::variance() const {
    if (count_ < 2U) {
        return 0.0f;
    }
    return m2_ / static_cast<float>(count_ - 1U);
}

float OnlineStatistics::stddev() const {
    const float v = variance();
    return (v > 0.0f) ? sqrtf(v) : 0.0f;
}

float OnlineStatistics::median() const {
    if (windowCount_ == 0U) {
        return 0.0f;
    }
    float tmp[app_config::PRED_ROLLING_WINDOW_SIZE];
    for (size_t i = 0U; i < windowCount_; ++i) {
        tmp[i] = window_[i];
    }
    insertionSort(tmp, windowCount_);
    return computeMedianSorted(tmp, windowCount_);
}

float OnlineStatistics::mad() const {
    if (windowCount_ < 2U) {
        return 0.0f;
    }
    const float med = median();
    float devs[app_config::PRED_ROLLING_WINDOW_SIZE];
    for (size_t i = 0U; i < windowCount_; ++i) {
        devs[i] = fabsf(window_[i] - med);
    }
    insertionSort(devs, windowCount_);
    return computeMedianSorted(devs, windowCount_);
}

float OnlineStatistics::recentSlope() const {
    if (windowCount_ < 3U) {
        return 0.0f;
    }
    // Extract chronological order oldest -> newest
    const size_t n    = windowCount_;
    const size_t base = (windowCount_ < app_config::PRED_ROLLING_WINDOW_SIZE) ? 0U : windowHead_;
    float sumX        = 0.0f;
    float sumY        = 0.0f;
    float sumXX       = 0.0f;
    float sumXY       = 0.0f;
    for (size_t i = 0U; i < n; ++i) {
        const float x = static_cast<float>(i);
        const float y = window_[(base + i) % app_config::PRED_ROLLING_WINDOW_SIZE];
        sumX += x;
        sumY += y;
        sumXX += x * x;
        sumXY += x * y;
    }
    const float nf    = static_cast<float>(n);
    const float denom = (nf * sumXX) - (sumX * sumX);
    if (fabsf(denom) < 1e-6f) {
        return 0.0f;
    }
    return ((nf * sumXY) - (sumX * sumY)) / denom;
}

void OnlineStatistics::restoreState(uint32_t cnt, float effCnt, float meanV, float m2V,
                                    float ewmaV, float minV, float maxV, uint32_t outliers,
                                    const float* winVals, size_t winCnt) {
    reset();
    count_          = cnt;
    effectiveCount_ = effCnt;
    mean_           = meanV;
    m2_             = (m2V >= 0.0f) ? m2V : 0.0f;
    ewma_           = ewmaV;
    minVal_         = minV;
    maxVal_         = maxV;
    outlierCount_   = outliers;
    if (winVals != nullptr && winCnt > 0U) {
        const size_t n =
            (winCnt > app_config::PRED_ROLLING_WINDOW_SIZE) ? app_config::PRED_ROLLING_WINDOW_SIZE
                                                            : winCnt;
        for (size_t i = 0U; i < n; ++i) {
            window_[i] = winVals[i];
        }
        windowCount_ = n;
        windowHead_  = n % app_config::PRED_ROLLING_WINDOW_SIZE;
    }
}

}  // namespace prediction
}  // namespace tankview
