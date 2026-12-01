#include <unity.h>

#include "DataQuality.h"
#include "HistoricalAggregator.h"
#include "LearningDataRepository.h"
#include "MockBoardHal.h"
#include "MockFileSystem.h"
#include "MockKeyValueStore.h"
#include "OperationalStatistics.h"
#include "StorageManager.h"
#include "TimeService.h"

using namespace tankview;
using namespace tankview::hal;
using namespace tankview::storage;
using namespace tankview::sensors;
using namespace tankview::stats;
using namespace tankview::learning;
using namespace tankview::timesvc;

void setUp() {}
void tearDown() {}

void test_time_service_boot_id_separation_rollover_and_missing_wall_clock() {
    MockClock         clock;
    MockKeyValueStore kv;
    kv.init();

    // Boot 1
    TimeService ts1(clock, &kv);
    ts1.init();
    TEST_ASSERT_EQUAL_UINT32(1U, ts1.getBootId());
    TEST_ASSERT_FALSE(ts1.hasValidWallClock());

    clock.setMillis(0xFFFFFF00UL);  // Near 32-bit rollover
    const TimeStampRecord a = ts1.now();
    clock.advanceMs(512UL);         // Wrapped past 0
    const TimeStampRecord b = ts1.now();
    uint64_t durMs = 0ULL;
    TEST_ASSERT_TRUE(TimeService::computeDurationMs(a, b, durMs));
    TEST_ASSERT_EQUAL_UINT64(512ULL, durMs);

    // Boot 2: monotonic timestamps across different boots MUST NOT be combined without wall-clock!
    TimeService ts2(clock, &kv);
    ts2.init();
    TEST_ASSERT_EQUAL_UINT32(2U, ts2.getBootId());
    const TimeStampRecord c = ts2.now();
    TEST_ASSERT_FALSE(TimeService::computeDurationMs(a, c, durMs));

    // Once valid wall-clock is synced, cross-boot duration works cleanly
    TEST_ASSERT_TRUE(ts2.setWallClockEpoch(1760000000ULL, TimeSource::USER_MANUAL, 2UL));
    TEST_ASSERT_TRUE(ts2.hasValidWallClock());
}

void test_calendar_aggregation_rejected_when_unsynced_and_allowed_when_synced() {
    MockClock         clock;
    MockKeyValueStore kv;
    MockFileSystem    fs;
    TimeService       timeSvc(clock, &kv);
    StorageManager    mgr(kv, fs, clock, timeSvc);
    kv.init();
    timeSvc.init();
    mgr.init();

    // Calendar aggregation MUST be rejected when wall-clock time is unavailable
    HistoricalAggregateSummary sum{};
    TEST_ASSERT_EQUAL(StorageResult::INVALID_DATA,
                      mgr.computeAggregate(AggregationWindowMode::CALENDAR_DAILY, sum));
    TEST_ASSERT_FALSE(sum.calendarWindowValid);

    // Boot-relative aggregation works offline without wall-clock
    PersistedPumpSession s{};
    s.sessionId            = 1U;
    s.bootId               = timeSvc.getBootId();
    s.monotonicDurationSec = 180UL;
    s.durationKnown        = true;
    s.normalCompletion     = true;
    s.dataQuality          = DataQuality::VALID;
    mgr.finalizeDurablePumpSession(s);

    TEST_ASSERT_EQUAL(StorageResult::SUCCESS,
                      mgr.computeAggregate(AggregationWindowMode::BOOT_RELATIVE, sum));
    TEST_ASSERT_EQUAL_UINT32(1U, sum.sessionCount);
    TEST_ASSERT_EQUAL_UINT32(180UL, sum.averagePumpingDurationSec);

    // Sync wall-clock & add a synced session -> CALENDAR_DAILY succeeds
    timeSvc.setWallClockEpoch(1760001000ULL, TimeSource::USER_MANUAL);
    PersistedPumpSession s2 = s;
    s2.sessionId            = 2U;
    s2.monotonicDurationSec = 300UL;
    mgr.finalizeDurablePumpSession(s2);

    HistoricalAggregateSummary calSum{};
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS,
                      mgr.computeAggregate(AggregationWindowMode::CALENDAR_DAILY, calSum));
    TEST_ASSERT_TRUE(calSum.calendarWindowValid);
    TEST_ASSERT_EQUAL_UINT32(1U, calSum.sessionCount);
    TEST_ASSERT_EQUAL_UINT32(300UL, calSum.averagePumpingDurationSec);
}

void test_operational_statistics_and_periodic_checkpointing() {
    MockClock         clock;
    MockKeyValueStore kv;
    kv.init();

    OperationalStatistics st(&kv);
    st.recordPumpStart();
    st.recordCompletedSession(120UL, true);
    st.recordPumpStart();
    st.recordCompletedSession(240UL, true);
    st.recordSensorFailure();

    // Not checkpointed until interval elapses
    st.checkpointIfDue(10000UL, 600UL);
    TEST_ASSERT_EQUAL_UINT32(0U, st.getCheckpointCount());
    TEST_ASSERT_TRUE(st.isDirty());

    // After 600s -> checkpoint writes once to NVS
    st.checkpointIfDue(605000UL, 600UL);
    TEST_ASSERT_EQUAL_UINT32(1U, st.getCheckpointCount());
    TEST_ASSERT_FALSE(st.isDirty());

    // Reload across simulated reboot
    OperationalStatistics reloaded(&kv);
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, reloaded.load());
    const OperationalStatsSnapshot snap = reloaded.getSnapshot(1000UL, 5U);
    TEST_ASSERT_EQUAL_UINT32(2U, snap.totalCompletedSessions);
    TEST_ASSERT_EQUAL_UINT64(360ULL, snap.totalCommandedPumpRuntimeSec);
    TEST_ASSERT_EQUAL_UINT32(180UL, snap.averageCompletedSessionSec);
    TEST_ASSERT_EQUAL_UINT32(120UL, snap.shortestCompletedSessionSec);
    TEST_ASSERT_EQUAL_UINT32(240UL, snap.longestCompletedSessionSec);
    TEST_ASSERT_EQUAL_UINT32(1U, snap.sensorFailureCount);
}

void test_data_quality_learning_eligibility_and_simulated_exclusion() {
    // 1. Float switch normal cycle -> timingLearningEligible=true, volumetricLearningEligible=false
    SessionQualityInput floatIn{};
    floatIn.normalCompletion  = true;
    floatIn.calibrationValid  = true;
    floatIn.hasValidTiming    = true;
    floatIn.sensorType        = SensorType::FLOAT_SWITCH;
    floatIn.sensorHealthStart = SensorHealthState::HEALTHY;
    floatIn.sensorHealthStop  = SensorHealthState::HEALTHY;
    const DataQuality fq = classifySessionQuality(floatIn);
    TEST_ASSERT_EQUAL(DataQuality::VALID, fq);
    const LearningEligibility fe = evaluateSessionLearningEligibility(floatIn, fq);
    TEST_ASSERT_TRUE(fe.timingLearningEligible);
    TEST_ASSERT_FALSE(fe.volumetricLearningEligible);

    // 2. Simulated session MUST NEVER be eligible for production learning!
    SessionQualityInput simIn = floatIn;
    simIn.simulated           = true;
    const DataQuality sq      = classifySessionQuality(simIn);
    TEST_ASSERT_EQUAL(DataQuality::SIMULATED, sq);
    const LearningEligibility se = evaluateSessionLearningEligibility(simIn, sq);
    TEST_ASSERT_FALSE(se.timingLearningEligible);
    TEST_ASSERT_FALSE(se.volumetricLearningEligible);
    TEST_ASSERT_FALSE(se.cloudSyncEligible);

    // 3. LearningDataRepository filters by sensor/calibration revision & excludes SIMULATED
    MockClock         clock;
    MockKeyValueStore kv;
    MockFileSystem    fs;
    TimeService       timeSvc(clock, &kv);
    StorageManager    mgr(kv, fs, clock, timeSvc);
    kv.init();
    timeSvc.init();
    mgr.init();

    PersistedPumpSession realPres{};
    realPres.sessionId                  = 1U;
    realPres.configuredPrimarySensor    = SensorType::PRESSURE_HX710;
    realPres.configRevision             = 2U;
    realPres.calibrationRevision        = 4U;
    realPres.monotonicDurationSec       = 200UL;
    realPres.durationKnown              = true;
    realPres.normalCompletion           = true;
    realPres.dataQuality                = DataQuality::VALID;
    realPres.timingLearningEligible     = true;
    realPres.volumetricLearningEligible = true;
    mgr.finalizeDurablePumpSession(realPres);

    PersistedPumpSession simPres = realPres;
    simPres.sessionId            = 2U;
    simPres.dataQuality          = DataQuality::SIMULATED;
    mgr.finalizeDurablePumpSession(simPres);

    LearningQueryFilter f = LearningQueryFilter::createProductionDefault(8U);
    f.sensorType                = SensorType::PRESSURE_HX710;
    f.calibrationRevision       = 4U;
    f.requireVolumetricEligible = true;
    PersistedPumpSession out[4];
    size_t count = 0U;
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS,
                      mgr.getLearningRepository().querySessions(f, out, count));
    TEST_ASSERT_EQUAL_UINT32(1U, count);
    TEST_ASSERT_EQUAL_UINT32(1U, out[0].sessionId);

    DataQualitySummary qSum{};
    mgr.getLearningRepository().getDataQualitySummary(qSum);
    TEST_ASSERT_EQUAL_UINT32(2U, qSum.totalSessions);
    TEST_ASSERT_EQUAL_UINT32(1U, qSum.validSessions);
    TEST_ASSERT_EQUAL_UINT32(1U, qSum.simulatedSessions);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_time_service_boot_id_separation_rollover_and_missing_wall_clock);
    RUN_TEST(test_calendar_aggregation_rejected_when_unsynced_and_allowed_when_synced);
    RUN_TEST(test_operational_statistics_and_periodic_checkpointing);
    RUN_TEST(test_data_quality_learning_eligibility_and_simulated_exclusion);
    return UNITY_END();
}
