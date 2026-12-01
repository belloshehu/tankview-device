#ifndef TANKVIEW_TANK_MODEL_H
#define TANKVIEW_TANK_MODEL_H

#include <stddef.h>
#include <stdint.h>

#include "app_config.h"
#include "optional_value.h"

namespace tankview {
namespace tank {

enum class TankGeometryType : uint8_t {
    UNCONFIGURED = 0,
    VERTICAL_CYLINDER,
    RECTANGULAR,
    HORIZONTAL_CYLINDER,
    CUSTOM_LOOKUP_TABLE
};

enum class TankValidationError : uint8_t {
    NONE = 0,
    GEOMETRY_UNCONFIGURED,
    INVALID_HEIGHT,
    INVALID_CAPACITY,
    INVALID_MEASURABLE_RANGE,
    INVALID_OFFSET,
    INVALID_THRESHOLDS,
    INVALID_LOOKUP_TABLE
};

struct DepthVolumePoint {
    float depthMeters;
    float volumeLiters;
};

struct TankThresholds {
    float lowLevelPct;       // e.g. 25%
    float highLevelPct;      // e.g. 90%
    float criticalHighPct;   // e.g. 96%
};

struct TankConfiguration {
    TankGeometryType geometry;
    float            heightMeters;
    float            capacityLiters;
    float            minMeasurableDepthMeters;
    float            maxMeasurableDepthMeters;
    float            sensorOffsetMeters;
    TankThresholds   thresholds;
    size_t           lookupCount;
    DepthVolumePoint lookupTable[app_config::TANK_MAX_LOOKUP_POINTS];

    static TankConfiguration createUnconfigured();
    static TankConfiguration createVerticalCylinder(float heightMeters, float capacityLiters);
    static TankConfiguration createRectangular(float heightMeters, float capacityLiters);
    static TankConfiguration createHorizontalCylinder(float diameterMeters, float capacityLiters);
};

// Computes validated water-depth percentage, water volume (liters), and water-volume percentage.
// Explicitly distinguishes depth % from volume % (critical for horizontal cylinders & custom tanks).
// Never invents a volume if geometry or capacity is unconfigured/invalid.
class TankModel {
public:
    TankModel();
    explicit TankModel(const TankConfiguration& config);

    TankValidationError configure(const TankConfiguration& config);
    static TankValidationError validate(const TankConfiguration& config);

    bool isConfigured() const { return valid_; }
    TankValidationError getValidationError() const { return validationError_; }
    const TankConfiguration& getConfig() const { return config_; }

    // Depth percentage = 100 * depth / heightMeters (bounded [0, 100]).
    OptionalFloat computeDepthPercent(float depthMeters) const;

    // Volume in liters based on tank geometry (returns none if unconfigured/invalid).
    OptionalFloat computeVolumeLiters(float depthMeters) const;

    // Volume percentage = 100 * volumeLiters / capacityLiters (differs from depth % for non-prismatic tanks).
    OptionalFloat computeVolumePercent(float depthMeters) const;

    // Convenience: convert a water-depth percentage back to depth in meters and volume in liters.
    OptionalFloat depthFromPercent(float depthPercent) const;
    OptionalFloat volumeFromDepthPercent(float depthPercent) const;

private:
    float computeHorizontalCylinderFraction(float depthMeters) const;
    OptionalFloat interpolateLookupVolume(float depthMeters) const;

    TankConfiguration   config_;
    bool                valid_;
    TankValidationError validationError_;
};

}  // namespace tank
}  // namespace tankview

#endif  // TANKVIEW_TANK_MODEL_H
