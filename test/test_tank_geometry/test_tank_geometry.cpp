#include <unity.h>

#include "TankModel.h"

using namespace tankview;
using namespace tankview::tank;

void setUp() {}
void tearDown() {}

void test_unconfigured_tank_reports_volume_unavailable() {
    TankModel model;
    TEST_ASSERT_FALSE(model.isConfigured());
    TEST_ASSERT_FALSE(model.computeDepthPercent(1.0f).hasValue());
    TEST_ASSERT_FALSE(model.computeVolumeLiters(1.0f).hasValue());
    TEST_ASSERT_FALSE(model.computeVolumePercent(1.0f).hasValue());
}

void test_vertical_cylinder_and_rectangular_proportional_volume() {
    TankModel cyl(TankConfiguration::createVerticalCylinder(2.0f, 2000.0f));
    TEST_ASSERT_TRUE(cyl.isConfigured());

    const OptionalFloat dPct = cyl.computeDepthPercent(1.0f);
    const OptionalFloat vol  = cyl.computeVolumeLiters(1.0f);
    const OptionalFloat vPct = cyl.computeVolumePercent(1.0f);
    TEST_ASSERT_TRUE(dPct.hasValue());
    TEST_ASSERT_TRUE(vol.hasValue());
    TEST_ASSERT_TRUE(vPct.hasValue());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 50.0f, dPct.value);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 1000.0f, vol.value);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 50.0f, vPct.value);

    TankModel rect(TankConfiguration::createRectangular(1.5f, 3000.0f));
    TEST_ASSERT_TRUE(rect.isConfigured());
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 1000.0f, rect.computeVolumeLiters(0.5f).value);
}

void test_horizontal_cylinder_distinguishes_depth_and_volume_percent() {
    TankModel horiz(TankConfiguration::createHorizontalCylinder(2.0f, 4000.0f));
    TEST_ASSERT_TRUE(horiz.isConfigured());

    // At 50% depth (h = R), circular segment is exactly half the circle.
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 50.0f, horiz.computeDepthPercent(1.0f).value);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 2000.0f, horiz.computeVolumeLiters(1.0f).value);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 50.0f, horiz.computeVolumePercent(1.0f).value);

    // At 25% depth (h = 0.5m of 2.0m diameter), volume fraction is ~19.55% (NOT 25%!).
    const OptionalFloat dPct25 = horiz.computeDepthPercent(0.5f);
    const OptionalFloat vPct25 = horiz.computeVolumePercent(0.5f);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 25.0f, dPct25.value);
    TEST_ASSERT_FLOAT_WITHIN(0.3f, 19.55f, vPct25.value);
    TEST_ASSERT_TRUE(dPct25.value > vPct25.value + 4.0f);
}

void test_custom_lookup_table_interpolation_and_validation() {
    TankConfiguration cfg = TankConfiguration::createUnconfigured();
    cfg.geometry          = TankGeometryType::CUSTOM_LOOKUP_TABLE;
    cfg.heightMeters      = 2.0f;
    cfg.capacityLiters    = 1500.0f;
    cfg.minMeasurableDepthMeters = 0.0f;
    cfg.maxMeasurableDepthMeters = 2.0f;
    cfg.lookupCount       = 3U;
    cfg.lookupTable[0]    = {0.0f, 0.0f};
    cfg.lookupTable[1]    = {1.0f, 500.0f};
    cfg.lookupTable[2]    = {2.0f, 1500.0f};

    TankModel model;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TankValidationError::NONE),
                            static_cast<uint8_t>(model.configure(cfg)));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 250.0f, model.computeVolumeLiters(0.5f).value);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 1000.0f, model.computeVolumeLiters(1.5f).value);

    // Non-monotonic table must be rejected
    cfg.lookupTable[2] = {0.8f, 1500.0f};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TankValidationError::INVALID_LOOKUP_TABLE),
                            static_cast<uint8_t>(model.configure(cfg)));
    TEST_ASSERT_FALSE(model.isConfigured());
}

void test_invalid_tank_dimensions_rejected() {
    TankModel model;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TankValidationError::INVALID_HEIGHT),
                            static_cast<uint8_t>(model.configure(
                                TankConfiguration::createVerticalCylinder(0.0f, 1000.0f))));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TankValidationError::INVALID_CAPACITY),
                            static_cast<uint8_t>(model.configure(
                                TankConfiguration::createVerticalCylinder(2.0f, -10.0f))));
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_unconfigured_tank_reports_volume_unavailable);
    RUN_TEST(test_vertical_cylinder_and_rectangular_proportional_volume);
    RUN_TEST(test_horizontal_cylinder_distinguishes_depth_and_volume_percent);
    RUN_TEST(test_custom_lookup_table_interpolation_and_validation);
    RUN_TEST(test_invalid_tank_dimensions_rejected);
    return UNITY_END();
}
