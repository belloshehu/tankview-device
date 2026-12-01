#include <unity.h>

#include "MockBoardHal.h"
#include "MockFileSystem.h"
#include "MockKeyValueStore.h"
#include "StorageManager.h"
#include "TimeService.h"

using namespace tankview;
using namespace tankview::hal;
using namespace tankview::storage;
using namespace tankview::sensors;
using namespace tankview::pump;
using namespace tankview::timesvc;

void setUp() {}
void tearDown() {}

void test_interrupted_session_detection_and_recovery_after_power_loss() {
    MockClock         clock;
    MockKeyValueStore kv;
    MockFileSystem    fs;
    TimeService       timeSvc1(clock, &kv);
    StorageManager    boot1(kv, fs, clock, timeSvc1);
    kv.init();
    timeSvc1.init();
    boot1.init();

    // Persist durable session-start marker BEFORE pump activation
    ActiveSessionMarker marker{};
    marker.sessionId          = 55U;
    marker.bootId             = timeSvc1.getBootId();
    marker.startMonotonicMs   = 10000UL;
    marker.configRevision     = 2U;
    marker.calibrationRevision = 1U;
    marker.primarySensor      = SensorType::FLOAT_SWITCH;
    marker.operatingMode      = PumpMode::AUTOMATIC;
    marker.hasStartFloatActive = true;
    marker.startFloatActive   = true;
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, boot1.beginDurablePumpSession(marker));

    // Sudden power loss! (finalizeDurablePumpSession was NEVER called.)
    // Reboot -> Boot 2 must detect unfinished marker, record INCOMPLETE session,
    // mark duration unknown, exclude from learning, and clear marker.
    TimeService    timeSvc2(clock, &kv);
    StorageManager boot2(kv, fs, clock, timeSvc2);
    timeSvc2.init();
    const StorageInitReport rep = boot2.init();

    TEST_ASSERT_TRUE(rep.interruptedSession.interruptedDetected);
    TEST_ASSERT_FALSE(rep.interruptedSession.duplicateAvoided);
    TEST_ASSERT_EQUAL_UINT32(55U, rep.interruptedSession.recoveredSessionId);
    TEST_ASSERT_FALSE(boot2.getSafetyMetadata().activeSession.active);
    TEST_ASSERT_EQUAL_UINT32(1U, boot2.getSessionLog().getValidRecordCount());

    HistoricalRecordEnvelope env{};
    size_t got = 0U;
    boot2.getSessionLog().readPageFromNewest(0U, 1U, &env, got);
    TEST_ASSERT_EQUAL_UINT32(1U, got);
    TEST_ASSERT_EQUAL(DataQuality::INCOMPLETE, env.dataQuality);

    PersistedPumpSession rec{};
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS,
                      PersistedPumpSession::decode(env.payload, env.payloadLength, rec));
    TEST_ASSERT_TRUE(rec.interrupted);
    TEST_ASSERT_FALSE(rec.durationKnown);
    TEST_ASSERT_FALSE(rec.timingLearningEligible);
    TEST_ASSERT_FALSE(rec.volumetricLearningEligible);
    TEST_ASSERT_EQUAL(PumpStopReason::POWER_INTERRUPTION, rec.stopReason);
}

void test_power_loss_between_session_finalization_and_marker_clear_avoids_duplicates() {
    MockClock         clock;
    MockKeyValueStore kv;
    MockFileSystem    fs;
    TimeService       timeSvc1(clock, &kv);
    StorageManager    boot1(kv, fs, clock, timeSvc1);
    kv.init();
    timeSvc1.init();
    boot1.init();

    ActiveSessionMarker marker{};
    marker.sessionId     = 77U;
    marker.bootId        = timeSvc1.getBootId();
    marker.primarySensor = SensorType::PRESSURE_HX710;
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, boot1.beginDurablePumpSession(marker));

    // Persist session, then simulate power cut BEFORE marker clear by restoring active marker
    // while keeping lastFinalizedSessionId == 77U
    PersistedPumpSession s{};
    s.sessionId               = 77U;
    s.bootId                  = timeSvc1.getBootId();
    s.monotonicDurationSec    = 120UL;
    s.durationKnown           = true;
    s.normalCompletion        = true;
    s.configuredPrimarySensor = SensorType::PRESSURE_HX710;
    s.dataQuality             = DataQuality::VALID;
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, boot1.finalizeDurablePumpSession(s));
    TEST_ASSERT_EQUAL_UINT32(1U, boot1.getSessionLog().getValidRecordCount());

    // Simulate power loss leaving marker still active alongside lastFinalizedSessionId == 77U
    PersistentSafetyMetadata sm = boot1.getSafetyMetadata();
    sm.activeSession            = marker;
    sm.activeSession.active     = true;
    sm.lastFinalizedSessionId   = 77U;
    boot1.persistSafetyMetadata(sm);

    // Reboot -> MUST detect duplicate already finalized, clear marker, and keep count == 1!
    TimeService    timeSvc2(clock, &kv);
    StorageManager boot2(kv, fs, clock, timeSvc2);
    timeSvc2.init();
    const StorageInitReport rep = boot2.init();
    TEST_ASSERT_FALSE(rep.interruptedSession.interruptedDetected);
    TEST_ASSERT_TRUE(rep.interruptedSession.duplicateAvoided);
    TEST_ASSERT_EQUAL_UINT32(1U, boot2.getSessionLog().getValidRecordCount());
}

void test_partial_truncated_record_tail_recovery_preserves_prior_valid_records() {
    MockClock         clock;
    MockKeyValueStore kv;
    MockFileSystem    fs;
    TimeService       timeSvc(clock, &kv);
    StorageManager    mgr(kv, fs, clock, timeSvc);
    kv.init();
    timeSvc.init();
    mgr.init();

    // Append 2 valid water-level records
    for (int i = 0; i < 2; ++i) {
        PersistedWaterLevelRecord wr{};
        wr.sensorType       = SensorType::PRESSURE_HX710;
        wr.waterLevelPct    = OptionalFloat::some(30.0f + i * 10.0f);
        wr.measurementValid = true;
        mgr.enqueueWaterLevel(wr, 1U, false);
    }
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, mgr.flushPendingWrites());
    TEST_ASSERT_EQUAL_UINT32(2U, mgr.getWaterLevelLog().getValidRecordCount());

    // Inject power-loss truncated append on 3rd record (only 22 bytes written!)
    fs.injectPartialNextAppend(22U);
    PersistedWaterLevelRecord wr3{};
    wr3.sensorType       = SensorType::PRESSURE_HX710;
    wr3.waterLevelPct    = OptionalFloat::some(60.0f);
    wr3.measurementValid = true;
    mgr.enqueueWaterLevel(wr3, 1U, false);
    TEST_ASSERT_EQUAL(StorageResult::WRITE_FAILED, mgr.flushPendingWrites());

    // Reboot & recover: MUST repair trailing 22 garbage bytes and preserve BOTH prior valid records!
    StorageManager recovered(kv, fs, clock, timeSvc);
    const StorageInitReport rep = recovered.init();
    TEST_ASSERT_TRUE(rep.historicalCorruptionRepaired);
    TEST_ASSERT_EQUAL_UINT32(2U, recovered.getWaterLevelLog().getValidRecordCount());
}

void test_fs_mount_failure_never_auto_formats_and_marker_failure_blocks_activation() {
    MockClock         clock;
    MockKeyValueStore kv;
    MockFileSystem    fs;
    fs.setFailMount(true);

    TimeService    timeSvc(clock, &kv);
    StorageManager mgr(kv, fs, clock, timeSvc);
    kv.init();
    timeSvc.init();
    const StorageInitReport rep = mgr.init();

    TEST_ASSERT_EQUAL(StorageResult::RECOVERY_REQUIRED, rep.fsStatus);
    TEST_ASSERT_FALSE(mgr.getTelemetrySnapshot().fsMounted);
    TEST_ASSERT_TRUE(mgr.getTelemetrySnapshot().recoveryRequired);

    // Failed required session marker write returns error so pump activation is prevented
    kv.setFailWrites(true);
    ActiveSessionMarker marker{};
    marker.sessionId = 99U;
    TEST_ASSERT_EQUAL(StorageResult::WRITE_FAILED, mgr.beginDurablePumpSession(marker));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_interrupted_session_detection_and_recovery_after_power_loss);
    RUN_TEST(test_power_loss_between_session_finalization_and_marker_clear_avoids_duplicates);
    RUN_TEST(test_partial_truncated_record_tail_recovery_preserves_prior_valid_records);
    RUN_TEST(test_fs_mount_failure_never_auto_formats_and_marker_failure_blocks_activation);
    return UNITY_END();
}
