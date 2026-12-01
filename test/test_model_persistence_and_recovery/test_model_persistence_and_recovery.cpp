#include <unity.h>

#include "MockBoardHal.h"
#include "MockFileSystem.h"
#include "MockKeyValueStore.h"
#include "ModelPersistenceService.h"
#include "PredictionEngine.h"
#include "PredictiveSimulator.h"
#include "TimeService.h"

using namespace tankview::prediction;
using namespace tankview::storage;
using namespace tankview::timesvc;
using namespace tankview::sensors;
using namespace tankview::sim;
using namespace tankview::hal;

void setUp() {}
void tearDown() {}

void test_model_checkpoint_recovery_and_power_outage_level_invalidation() {
    MockClock clk;
    MockKeyValueStore kv;
    MockFileSystem fs(512UL * 1024UL);
    kv.init();
    fs.mount();
    TimeService ts(clk, &kv);
    ts.init();

    ModelPersistenceService pers(fs, &kv);
    PredictionEngine eng1(clk, &ts, nullptr, &pers);

    PredictionEngineConfig cfg = PredictionEngineConfig::createProductionDefault();
    cfg.primarySensor          = SensorType::PRESSURE_HX710;
    cfg.tankGeometryValid      = true;
    cfg.tankCapacityLiters     = 1000.0f;
    cfg.calibrationValid       = true;
    cfg.installationVerified   = true;
    cfg.configRevision         = 3U;
    cfg.calibrationRevision    = 2U;
    cfg.isSimulationInstance   = true;
    cfg.allowSimulatedTraining = true;
    eng1.init(cfg);

    PredictiveSimulator sim(0x11223344UL);
    for (uint32_t i = 0U; i < 6U; ++i) {
        eng1.ingestCompletedSession(sim.makeSimulatedSession(
            i + 1U, SensorType::PRESSURE_HX710, 600UL, 30.0f, 90.0f, 600.0f, 3U, 2U));
    }
    LiveControlObservation live{};
    live.activeSensorType       = SensorType::PRESSURE_HX710;
    live.directMeasurementValid = true;
    live.hasLevelPct            = true;
    live.measuredLevelPct       = 75.0f;
    live.hasVolumeLiters        = true;
    live.measuredVolumeLiters   = 750.0f;
    eng1.stepEvaluation(live, nullptr);
    TEST_ASSERT_TRUE(eng1.isReady());

    TEST_ASSERT_EQUAL(static_cast<int>(StorageResult::SUCCESS),
                      static_cast<int>(eng1.persistModelsIfDirty(true)));
    TEST_ASSERT_EQUAL_UINT32(1U, pers.getSaveCount());

    // Simulate power cycle into a brand-new PredictionEngine instance
    PredictionEngine eng2(clk, &ts, nullptr, &pers);
    eng2.init(cfg);
    const ModelLoadReport rep = eng2.loadPersistedModels();
    TEST_ASSERT_TRUE(rep.loaded);
    TEST_ASSERT_FALSE(rep.corrupted);
    TEST_ASSERT_EQUAL_UINT32(6U, eng2.getDurationModel().getMetadata().trainingSampleCount);
    TEST_ASSERT_TRUE(eng2.getDurationModel().getMetadata().ready);

    // Section 28: Old water-level estimate MUST NOT be restored as a current trusted measurement!
    TEST_ASSERT_FALSE(eng2.getWaterLevelEstimator().hasTrustedAnchor());
    TEST_ASSERT_EQUAL(static_cast<int>(EstimationSource::UNKNOWN),
                      static_cast<int>(eng2.getWaterLevelEstimator().getEstimate().source));
}

void test_dual_slot_corruption_fallback_and_schema_mismatch() {
    MockClock clk;
    MockKeyValueStore kv;
    MockFileSystem fs(512UL * 1024UL);
    kv.init();
    fs.mount();

    ModelPersistenceService pers(fs, &kv);
    ModelBundleState b{};
    b.configRevision                  = 1U;
    b.calibrationRevision             = 1U;
    b.sensorType                      = SensorType::FLOAT_SWITCH;
    b.durationMeta.trainingSampleCount = 5U;

    // Save twice so both Slot A (seq 1) and Slot B (seq 2) exist
    TEST_ASSERT_EQUAL(static_cast<int>(StorageResult::SUCCESS),
                      static_cast<int>(pers.saveBundle(b)));
    b.durationMeta.trainingSampleCount = 7U;
    TEST_ASSERT_EQUAL(static_cast<int>(StorageResult::SUCCESS),
                      static_cast<int>(pers.saveBundle(b)));

    // Corrupt Slot B (newer slot) -> must cleanly recover Slot A!
    const uint8_t garbage[64] = {0xDE, 0xAD, 0xBE, 0xEF};
    fs.writeFile(ModelPersistenceService::kSlotBPath, garbage, sizeof(garbage));

    ModelBundleState loaded{};
    const ModelLoadReport rep = pers.loadBundle(loaded, 1U, 1U, SensorType::FLOAT_SWITCH);
    TEST_ASSERT_TRUE(rep.loaded);
    TEST_ASSERT_TRUE(rep.recoveredFromBackupSlot);
    TEST_ASSERT_EQUAL_UINT32(5U, loaded.durationMeta.trainingSampleCount);

    // Corrupt Slot A as well -> returns CORRUPTED_RECORD cleanly
    fs.writeFile(ModelPersistenceService::kSlotAPath, garbage, sizeof(garbage));
    const ModelLoadReport repBoth = pers.loadBundle(loaded, 1U, 1U, SensorType::FLOAT_SWITCH);
    TEST_ASSERT_FALSE(repBoth.loaded);
    TEST_ASSERT_TRUE(repBoth.corrupted);
    TEST_ASSERT_EQUAL(static_cast<int>(StorageResult::CORRUPTED_RECORD),
                      static_cast<int>(repBoth.status));
}

void test_config_and_calibration_incompatibility_invalidates_persisted_models() {
    MockClock clk;
    MockKeyValueStore kv;
    MockFileSystem fs(512UL * 1024UL);
    kv.init();
    fs.mount();

    ModelPersistenceService pers(fs, &kv);
    ModelBundleState b{};
    b.configRevision      = 4U;
    b.calibrationRevision = 2U;
    b.sensorType          = SensorType::PRESSURE_HX710;
    TEST_ASSERT_EQUAL(static_cast<int>(StorageResult::SUCCESS),
                      static_cast<int>(pers.saveBundle(b)));

    // Different calibration revision -> incompatible!
    ModelBundleState out{};
    const ModelLoadReport calRep = pers.loadBundle(out, 4U, 3U, SensorType::PRESSURE_HX710);
    TEST_ASSERT_FALSE(calRep.loaded);
    TEST_ASSERT_TRUE(calRep.incompatibleConfig);

    // Different config revision -> incompatible!
    const ModelLoadReport cfgRep = pers.loadBundle(out, 5U, 2U, SensorType::PRESSURE_HX710);
    TEST_ASSERT_FALSE(cfgRep.loaded);
    TEST_ASSERT_TRUE(cfgRep.incompatibleConfig);

    // Different sensor type -> incompatible!
    const ModelLoadReport senRep = pers.loadBundle(out, 4U, 2U, SensorType::FLOAT_SWITCH);
    TEST_ASSERT_FALSE(senRep.loaded);
    TEST_ASSERT_TRUE(senRep.incompatibleConfig);
}

void test_reset_learned_models_erases_persistence_cleanly() {
    MockClock clk;
    MockKeyValueStore kv;
    MockFileSystem fs(512UL * 1024UL);
    kv.init();
    fs.mount();

    ModelPersistenceService pers(fs, &kv);
    PredictionEngine eng(clk, nullptr, nullptr, &pers);
    PredictionEngineConfig cfg = PredictionEngineConfig::createProductionDefault();
    cfg.configRevision         = 1U;
    cfg.calibrationRevision    = 1U;
    cfg.isSimulationInstance   = true;
    cfg.allowSimulatedTraining = true;
    eng.init(cfg);

    PredictiveSimulator sim;
    for (uint32_t i = 0U; i < 6U; ++i) {
        eng.ingestCompletedSession(
            sim.makeSimulatedSession(i + 1U, SensorType::FLOAT_SWITCH, 400UL, 0, 0, 0, 1U, 1U));
    }
    eng.persistModelsIfDirty(true);
    TEST_ASSERT_EQUAL(static_cast<int>(StorageResult::SUCCESS),
                      static_cast<int>(eng.resetLearnedModels()));
    TEST_ASSERT_EQUAL_UINT32(0U, eng.getDurationModel().getMetadata().trainingSampleCount);

    ModelBundleState out{};
    const ModelLoadReport rep = pers.loadBundle(out, 1U, 1U, SensorType::FLOAT_SWITCH);
    TEST_ASSERT_FALSE(rep.loaded);
    TEST_ASSERT_EQUAL(static_cast<int>(StorageResult::NOT_FOUND), static_cast<int>(rep.status));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_model_checkpoint_recovery_and_power_outage_level_invalidation);
    RUN_TEST(test_dual_slot_corruption_fallback_and_schema_mismatch);
    RUN_TEST(test_config_and_calibration_incompatibility_invalidates_persisted_models);
    RUN_TEST(test_reset_learned_models_erases_persistence_cleanly);
    return UNITY_END();
}
