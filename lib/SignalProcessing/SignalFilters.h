#ifndef TANKVIEW_SIGNAL_FILTERS_H
#define TANKVIEW_SIGNAL_FILTERS_H

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace tankview {
namespace signal {

// Fixed-capacity median filter for spike rejection (zero dynamic allocation).
template <typename T, size_t Capacity>
class MedianFilter {
public:
    static_assert(Capacity >= 1U && Capacity <= 15U, "MedianFilter capacity must be 1..15");

    explicit MedianFilter(size_t windowSize = Capacity)
        : windowSize_(clampWindow(windowSize)), count_(0U), head_(0U) {
        reset();
    }

    void setWindowSize(size_t windowSize) {
        windowSize_ = clampWindow(windowSize);
        reset();
    }

    size_t getWindowSize() const { return windowSize_; }
    size_t getCount() const { return count_; }
    bool isFull() const { return count_ >= windowSize_; }

    void reset() {
        count_ = 0U;
        head_  = 0U;
        for (size_t i = 0U; i < Capacity; ++i) {
            samples_[i] = T{};
        }
    }

    T push(T sample) {
        samples_[head_] = sample;
        head_           = (head_ + 1U) % windowSize_;
        if (count_ < windowSize_) {
            ++count_;
        }
        return median();
    }

    T median() const {
        if (count_ == 0U) {
            return T{};
        }
        T sorted[Capacity];
        for (size_t i = 0U; i < count_; ++i) {
            sorted[i] = samples_[i];
        }
        // Insertion sort is optimal for small N (<= 15).
        for (size_t i = 1U; i < count_; ++i) {
            const T key = sorted[i];
            size_t j    = i;
            while (j > 0U && sorted[j - 1U] > key) {
                sorted[j] = sorted[j - 1U];
                --j;
            }
            sorted[j] = key;
        }
        return sorted[count_ / 2U];
    }

    T spread() const {
        if (count_ < 2U) {
            return T{};
        }
        T minV = samples_[0];
        T maxV = samples_[0];
        for (size_t i = 1U; i < count_; ++i) {
            if (samples_[i] < minV) {
                minV = samples_[i];
            }
            if (samples_[i] > maxV) {
                maxV = samples_[i];
            }
        }
        return maxV - minV;
    }

private:
    static size_t clampWindow(size_t w) {
        if (w < 1U) {
            return 1U;
        }
        return (w > Capacity) ? Capacity : w;
    }

    size_t windowSize_;
    size_t count_;
    size_t head_;
    T      samples_[Capacity];
};

// Fixed-capacity moving average filter with peak-to-peak spread reporting for noise detection.
template <size_t Capacity>
class MovingAverageFilter {
public:
    static_assert(Capacity >= 1U && Capacity <= 32U, "MovingAverageFilter capacity must be 1..32");

    explicit MovingAverageFilter(size_t windowSize = Capacity)
        : windowSize_(clampWindow(windowSize)), count_(0U), head_(0U), sum_(0.0f) {
        reset();
    }

    void setWindowSize(size_t windowSize) {
        windowSize_ = clampWindow(windowSize);
        reset();
    }

    size_t getWindowSize() const { return windowSize_; }
    size_t getCount() const { return count_; }
    bool isFull() const { return count_ >= windowSize_; }

    void reset() {
        count_ = 0U;
        head_  = 0U;
        sum_   = 0.0f;
        for (size_t i = 0U; i < Capacity; ++i) {
            samples_[i] = 0.0f;
        }
    }

    float push(float sample) {
        if (count_ == windowSize_) {
            sum_ -= samples_[head_];
        } else {
            ++count_;
        }
        samples_[head_] = sample;
        sum_ += sample;
        head_ = (head_ + 1U) % windowSize_;
        return mean();
    }

    float mean() const {
        return (count_ == 0U) ? 0.0f : (sum_ / static_cast<float>(count_));
    }

    float peakToPeak() const {
        if (count_ < 2U) {
            return 0.0f;
        }
        float minV = samples_[0];
        float maxV = samples_[0];
        for (size_t i = 1U; i < count_; ++i) {
            if (samples_[i] < minV) {
                minV = samples_[i];
            }
            if (samples_[i] > maxV) {
                maxV = samples_[i];
            }
        }
        return maxV - minV;
    }

private:
    static size_t clampWindow(size_t w) {
        if (w < 1U) {
            return 1U;
        }
        return (w > Capacity) ? Capacity : w;
    }

    size_t windowSize_;
    size_t count_;
    size_t head_;
    float  sum_;
    float  samples_[Capacity];
};

// Lightweight exponential moving average filter.
class EwmaFilter {
public:
    explicit EwmaFilter(float alpha = 0.3f)
        : alpha_(clampAlpha(alpha)), initialized_(false), value_(0.0f) {}

    void setAlpha(float alpha) { alpha_ = clampAlpha(alpha); }
    float getAlpha() const { return alpha_; }
    bool isInitialized() const { return initialized_; }
    float value() const { return value_; }

    void reset() {
        initialized_ = false;
        value_       = 0.0f;
    }

    float update(float sample) {
        if (!initialized_) {
            value_       = sample;
            initialized_ = true;
        } else {
            value_ = (alpha_ * sample) + ((1.0f - alpha_) * value_);
        }
        return value_;
    }

private:
    static float clampAlpha(float a) {
        if (a <= 0.01f) {
            return 0.01f;
        }
        if (a > 1.0f) {
            return 1.0f;
        }
        return a;
    }

    float alpha_;
    bool  initialized_;
    float value_;
};

// Detects when consecutive samples remain within a configurable tolerance band.
class StabilityDetector {
public:
    StabilityDetector(float tolerance = 1.0f, uint8_t requiredStableSamples = 3U)
        : tolerance_(tolerance < 0.0f ? 0.0f : tolerance),
          requiredSamples_(requiredStableSamples < 1U ? 1U : requiredStableSamples),
          stableCount_(0U),
          hasLast_(false),
          lastValue_(0.0f) {}

    void configure(float tolerance, uint8_t requiredStableSamples) {
        tolerance_       = (tolerance < 0.0f) ? 0.0f : tolerance;
        requiredSamples_ = (requiredStableSamples < 1U) ? 1U : requiredStableSamples;
        reset();
    }

    void reset() {
        stableCount_ = 0U;
        hasLast_     = false;
        lastValue_   = 0.0f;
    }

    bool update(float sample) {
        if (!hasLast_) {
            lastValue_   = sample;
            hasLast_     = true;
            stableCount_ = 1U;
            return isStable();
        }
        if (fabsf(sample - lastValue_) <= tolerance_) {
            if (stableCount_ < 255U) {
                ++stableCount_;
            }
        } else {
            stableCount_ = 1U;
        }
        lastValue_ = sample;
        return isStable();
    }

    bool isStable() const { return hasLast_ && stableCount_ >= requiredSamples_; }
    uint8_t getStableCount() const { return stableCount_; }

private:
    float   tolerance_;
    uint8_t requiredSamples_;
    uint8_t stableCount_;
    bool    hasLast_;
    float   lastValue_;
};

}  // namespace signal
}  // namespace tankview

#endif  // TANKVIEW_SIGNAL_FILTERS_H
