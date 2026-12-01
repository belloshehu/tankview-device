#include "TankModel.h"

#include <math.h>
#include <string.h>

namespace tankview {
namespace tank {

namespace {
constexpr float kPi = 3.14159265358979323846f;

float clampFloat(float v, float lo, float hi) {
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}
}  // namespace

TankConfiguration TankConfiguration::createUnconfigured() {
    TankConfiguration cfg{};
    cfg.geometry                 = TankGeometryType::UNCONFIGURED;
    cfg.heightMeters             = 0.0f;
    cfg.capacityLiters           = 0.0f;
    cfg.minMeasurableDepthMeters = 0.0f;
    cfg.maxMeasurableDepthMeters = 0.0f;
    cfg.sensorOffsetMeters       = 0.0f;
    cfg.thresholds               = {25.0f, 90.0f, 96.0f};
    cfg.lookupCount              = 0U;
    memset(cfg.lookupTable, 0, sizeof(cfg.lookupTable));
    return cfg;
}

TankConfiguration TankConfiguration::createVerticalCylinder(float heightMeters,
                                                            float capacityLiters) {
    TankConfiguration cfg        = createUnconfigured();
    cfg.geometry                 = TankGeometryType::VERTICAL_CYLINDER;
    cfg.heightMeters             = heightMeters;
    cfg.capacityLiters           = capacityLiters;
    cfg.minMeasurableDepthMeters = 0.0f;
    cfg.maxMeasurableDepthMeters = heightMeters;
    return cfg;
}

TankConfiguration TankConfiguration::createRectangular(float heightMeters, float capacityLiters) {
    TankConfiguration cfg        = createVerticalCylinder(heightMeters, capacityLiters);
    cfg.geometry                 = TankGeometryType::RECTANGULAR;
    return cfg;
}

TankConfiguration TankConfiguration::createHorizontalCylinder(float diameterMeters,
                                                              float capacityLiters) {
    TankConfiguration cfg        = createVerticalCylinder(diameterMeters, capacityLiters);
    cfg.geometry                 = TankGeometryType::HORIZONTAL_CYLINDER;
    return cfg;
}

TankModel::TankModel()
    : config_(TankConfiguration::createUnconfigured()),
      valid_(false),
      validationError_(TankValidationError::GEOMETRY_UNCONFIGURED) {}

TankModel::TankModel(const TankConfiguration& config) : TankModel() {
    configure(config);
}

TankValidationError TankModel::validate(const TankConfiguration& config) {
    if (config.geometry == TankGeometryType::UNCONFIGURED) {
        return TankValidationError::GEOMETRY_UNCONFIGURED;
    }
    if (!isfinite(config.heightMeters) || config.heightMeters <= 0.0f) {
        return TankValidationError::INVALID_HEIGHT;
    }
    if (!isfinite(config.capacityLiters) || config.capacityLiters <= 0.0f) {
        return TankValidationError::INVALID_CAPACITY;
    }
    if (!isfinite(config.minMeasurableDepthMeters) || !isfinite(config.maxMeasurableDepthMeters) ||
        config.minMeasurableDepthMeters < 0.0f ||
        config.maxMeasurableDepthMeters <= config.minMeasurableDepthMeters ||
        config.maxMeasurableDepthMeters > config.heightMeters + 0.001f) {
        return TankValidationError::INVALID_MEASURABLE_RANGE;
    }
    if (!isfinite(config.sensorOffsetMeters) ||
        fabsf(config.sensorOffsetMeters) > config.heightMeters) {
        return TankValidationError::INVALID_OFFSET;
    }
    if (!isfinite(config.thresholds.lowLevelPct) || !isfinite(config.thresholds.highLevelPct) ||
        !isfinite(config.thresholds.criticalHighPct) || config.thresholds.lowLevelPct < 0.0f ||
        config.thresholds.lowLevelPct >= config.thresholds.highLevelPct ||
        config.thresholds.highLevelPct > config.thresholds.criticalHighPct ||
        config.thresholds.criticalHighPct > 100.0f) {
        return TankValidationError::INVALID_THRESHOLDS;
    }

    if (config.geometry == TankGeometryType::CUSTOM_LOOKUP_TABLE) {
        if (config.lookupCount < 2U || config.lookupCount > app_config::TANK_MAX_LOOKUP_POINTS) {
            return TankValidationError::INVALID_LOOKUP_TABLE;
        }
        for (size_t i = 0U; i < config.lookupCount; ++i) {
            const DepthVolumePoint& pt = config.lookupTable[i];
            if (!isfinite(pt.depthMeters) || !isfinite(pt.volumeLiters) || pt.depthMeters < 0.0f ||
                pt.depthMeters > config.heightMeters + 0.001f || pt.volumeLiters < 0.0f ||
                pt.volumeLiters > config.capacityLiters + 0.01f) {
                return TankValidationError::INVALID_LOOKUP_TABLE;
            }
            if (i > 0U) {
                const DepthVolumePoint& prev = config.lookupTable[i - 1U];
                if (pt.depthMeters <= prev.depthMeters || pt.volumeLiters < prev.volumeLiters) {
                    return TankValidationError::INVALID_LOOKUP_TABLE;
                }
            }
        }
    }

    return TankValidationError::NONE;
}

TankValidationError TankModel::configure(const TankConfiguration& config) {
    validationError_ = validate(config);
    valid_           = (validationError_ == TankValidationError::NONE);
    if (valid_) {
        config_ = config;
    } else {
        config_ = TankConfiguration::createUnconfigured();
    }
    return validationError_;
}

OptionalFloat TankModel::computeDepthPercent(float depthMeters) const {
    if (!valid_ || !isfinite(depthMeters)) {
        return OptionalFloat::none();
    }
    const float clamped = clampFloat(depthMeters, 0.0f, config_.heightMeters);
    return OptionalFloat::some((clamped / config_.heightMeters) * 100.0f);
}

float TankModel::computeHorizontalCylinderFraction(float depthMeters) const {
    const float r = config_.heightMeters * 0.5f;
    const float h = clampFloat(depthMeters, 0.0f, config_.heightMeters);
    if (h <= 0.0f) {
        return 0.0f;
    }
    if (h >= config_.heightMeters) {
        return 1.0f;
    }
    const float cosArg = clampFloat((r - h) / r, -1.0f, 1.0f);
    const float rad    = acosf(cosArg);
    const float chord  = sqrtf(clampFloat((2.0f * r * h) - (h * h), 0.0f, r * r));
    const float area   = (r * r * rad) - ((r - h) * chord);
    const float total  = kPi * r * r;
    return clampFloat(area / total, 0.0f, 1.0f);
}

OptionalFloat TankModel::interpolateLookupVolume(float depthMeters) const {
    if (config_.lookupCount < 2U) {
        return OptionalFloat::none();
    }
    const float h = clampFloat(depthMeters, 0.0f, config_.heightMeters);
    if (h <= config_.lookupTable[0].depthMeters) {
        return OptionalFloat::some(config_.lookupTable[0].volumeLiters);
    }
    const size_t last = config_.lookupCount - 1U;
    if (h >= config_.lookupTable[last].depthMeters) {
        return OptionalFloat::some(config_.lookupTable[last].volumeLiters);
    }
    for (size_t i = 1U; i < config_.lookupCount; ++i) {
        const DepthVolumePoint& a = config_.lookupTable[i - 1U];
        const DepthVolumePoint& b = config_.lookupTable[i];
        if (h <= b.depthMeters) {
            const float span = b.depthMeters - a.depthMeters;
            if (span <= 0.0f) {
                return OptionalFloat::some(a.volumeLiters);
            }
            const float frac = (h - a.depthMeters) / span;
            return OptionalFloat::some(a.volumeLiters + frac * (b.volumeLiters - a.volumeLiters));
        }
    }
    return OptionalFloat::some(config_.lookupTable[last].volumeLiters);
}

OptionalFloat TankModel::computeVolumeLiters(float depthMeters) const {
    if (!valid_ || !isfinite(depthMeters)) {
        return OptionalFloat::none();
    }
    const float h = clampFloat(depthMeters, 0.0f, config_.heightMeters);
    switch (config_.geometry) {
        case TankGeometryType::VERTICAL_CYLINDER:
        case TankGeometryType::RECTANGULAR:
            return OptionalFloat::some(config_.capacityLiters * (h / config_.heightMeters));
        case TankGeometryType::HORIZONTAL_CYLINDER:
            return OptionalFloat::some(config_.capacityLiters *
                                       computeHorizontalCylinderFraction(h));
        case TankGeometryType::CUSTOM_LOOKUP_TABLE:
            return interpolateLookupVolume(h);
        case TankGeometryType::UNCONFIGURED:
        default:
            return OptionalFloat::none();
    }
}

OptionalFloat TankModel::computeVolumePercent(float depthMeters) const {
    const OptionalFloat vol = computeVolumeLiters(depthMeters);
    if (!vol.hasValue() || config_.capacityLiters <= 0.0f) {
        return OptionalFloat::none();
    }
    return OptionalFloat::some(clampFloat((vol.value / config_.capacityLiters) * 100.0f, 0.0f, 100.0f));
}

OptionalFloat TankModel::depthFromPercent(float depthPercent) const {
    if (!valid_ || !isfinite(depthPercent)) {
        return OptionalFloat::none();
    }
    const float pct = clampFloat(depthPercent, 0.0f, 100.0f);
    return OptionalFloat::some(config_.heightMeters * (pct / 100.0f));
}

OptionalFloat TankModel::volumeFromDepthPercent(float depthPercent) const {
    const OptionalFloat d = depthFromPercent(depthPercent);
    if (!d.hasValue()) {
        return OptionalFloat::none();
    }
    return computeVolumeLiters(d.value);
}

}  // namespace tank
}  // namespace tankview
