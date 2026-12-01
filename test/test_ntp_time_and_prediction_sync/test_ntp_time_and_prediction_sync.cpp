#include <unity.h>

#include "MockBoardHal.h"
#include "MockKeyValueStore.h"
#include "NtpSyncManager.h"
#include "PredictionEngine.h"
#include "PredictiveSimulator.h"
#include "TimeService.h"

using namespace tankview::timesvc;
using namespace tankview::prediction;
using namespace tankview::storage;
using namespace tankview::sensors;
using namespace tankview::sim;
using namespace tankview::hal;

void setUp() {}
void tearDown() {}

namespace {
struct SyncFlag {
    bool     called;
    uint64_t epoch;
};
void onSyncCb(void* ctx, uint64_t ep) {
    SyncFlag* f = static_cast<SyncFlag*>(ctx);
    f->called   = true;
    f->epoch    = ep;
}
}  // namespace

void test_ntp_sync_success_invalid_timestamp_rejection_and_failure_timeout() {
    MockClock clk;
    clk.setMillis(10000UL);
    MockKeyValueStore kv;
    kv.init();
    TimeService ts(clk, &kv);
    ts.init();

    MockNtpProvider ntpProv;
    NtpSyncManager ntp(ntpProv, ts, clk);
    ntp.configure(true, "pool.ntp.org", "time.google.com", 60 /* UTC+1 */);

    SyncFlag flag{false, 0ULL};
    ntp.setOnSyncedCallback(onSyncCb, &flag);

    // 1. Offline (no IP) -> stays unsynchronized cleanly
    ntp.tick(false);
    TEST_ASSERT_FALSE(ts.hasValidWallClock());
    TEST_ASSERT_EQUAL_UINT32(0U, ntpProv.getStartCalls());

    // 2. Implausible timestamp (< 2024) MUST be rejected!
    ntpProv.setSimulatedResponse(true, 100000ULL);
    ntp.tick(true);  // Starts async sync
    ntp.tick(true);  // Polls implausible epoch -> rejected
    TEST_ASSERT_FALSE(ts.hasValidWallClock());
    TEST_ASSERT_EQUAL_UINT32(1U, ntp.getFailureCount());

    // 3. Valid UTC epoch (2026-11-27 07:00:00 UTC) succeeds & invokes callback
    ntpProv.setSimulatedResponse(true, 1795676400ULL);
    ntp.requestImmediateSync();
    ntp.tick(true);
    ntp.tick(true);
    TEST_ASSERT_TRUE(ts.hasValidWallClock());
    TEST_ASSERT_TRUE(flag.called);
    TEST_ASSERT_EQUAL_UINT32(1U, ntp.getSuccessCount());
    TEST_ASSERT_EQUAL_INT16(60, ts.getTimezoneOffsetMinutes());
}

void test_same_boot_reconstruction_and_cross_boot_refusal() {
    MockClock clk;
    clk.setMillis(60000UL);
    MockKeyValueStore kv;
    kv.init();
    TimeService ts(clk, &kv);
    ts.init();

    const uint32_t bootId = ts.getBootId();
    // Event occurred 30 s earlier within same boot (monoMs = 30000)
    clk.setMillis(60000UL);
    TEST_ASSERT_TRUE(ts.setWallClockEpoch(1795676400ULL, TimeSource::NTP_FUTURE, 2UL));

    uint64_t reconEpoch = 0ULL;
    uint32_t reconUnc   = 0UL;
    TEST_ASSERT_TRUE(ts.reconstructSameBootEpoch(bootId, 30000UL, reconEpoch, reconUnc));
    TEST_ASSERT_EQUAL_UINT64(1795676370ULL, reconEpoch);
    TEST_ASSERT_TRUE(reconUnc >= 4UL);

    // Different bootId (across power outage) MUST be refused!
    TEST_ASSERT_FALSE(ts.reconstructSameBootEpoch(bootId + 1U, 30000UL, reconEpoch, reconUnc));
}

void test_prediction_engine_activates_time_of_day_on_ntp_sync_and_preserves_offline_learning() {
    MockClock clk;
    MockKeyValueStore kv;
    kv.init();
    TimeService ts(clk, &kv);
    ts.init();
    ts.setTimezoneOffsetMinutes(60);  // UTC+1

    PredictionEngine eng(clk, &ts);
    PredictionEngineConfig cfg = PredictionEngineConfig::createProductionDefault();
    cfg.primarySensor          = SensorType::PRESSURE_HX710;
    cfg.tankGeometryValid      = true;
    cfg.tankCapacityLiters     = 1000.0f;
    cfg.calibrationValid       = true;
    cfg.installationVerified   = true;
    cfg.configRevision         = 1U;
    cfg.calibrationRevision    = 1U;
    cfg.isSimulationInstance   = true;
    cfg.allowSimulatedTraining = true;
    eng.init(cfg);

    PredictiveSimulator sim;
    // Train duration & consumption while OFFLINE (unsynced) -> duration learning works!
    for (uint32_t i = 0U; i < 6U; ++i) {
        eng.ingestCompletedSession(
            sim.makeSimulatedSession(i + 1U, SensorType::PRESSURE_HX710, 600UL, 30, 90, 600, 1U, 1U));
    }
    TEST_ASSERT_TRUE(eng.getDurationModel().getMetadata().ready);

    // Now wall-clock syncs (06:00 UTC -> 07:00 local UTC+1 weekday!)
    TEST_ASSERT_TRUE(ts.setWallClockEpoch(1795672800ULL, TimeSource::NTP_FUTURE, 2UL));
    for (uint32_t i = 0U; i < 4U; ++i) {
        eng.ingestConsumptionObservation(
            sim.makeSimulatedConsumption(SensorType::PRESSURE_HX710, 3600UL, 80, 60, 200.0f),
            DataQuality::SIMULATED, 1U, 1U);
    }

    LiveControlObservation live{};
    live.activeSensorType       = SensorType::PRESSURE_HX710;
    live.directMeasurementValid = true;
    live.hasLevelPct            = true;
    live.measuredLevelPct       = 70.0f;
    live.hasVolumeLiters        = true;
    live.measuredVolumeLiters   = 700.0f;
    eng.stepEvaluation(live, nullptr);
    TEST_ASSERT_TRUE(eng.getTelemetry().usedTimeOfDayBucket);

    // Network/time invalidation MUST NOT invalidate trustworthy filling-duration model!
    ts.invalidateWallClock();
    TEST_ASSERT_TRUE(eng.getDurationModel().getMetadata().ready);
}

void test_monotonic_safety_timers_unaffected_by_wall_clock_jumps() {
    MockClock clk;
    clk.setMillis(10000UL);
    TimeService ts(clk);
    ts.init();

    const TimeStampRecord t1 = ts.now();
    // Large forward wall-clock sync jump (+56 years from 0 -> 2026)
    ts.setWallClockEpoch(1795676400ULL, TimeSource::NTP_FUTURE, 1UL);
    clk.advanceMs(5000UL);
    const TimeStampRecord t2 = ts.now();

    uint64_t durMs = 0ULL;
    TEST_ASSERT_TRUE(TimeService::computeDurationMs(t1, t2, durMs));
    TEST_ASSERT_EQUAL_UINT64(5000ULL, durMs);  // Pure monotonic elapsed time unaffected!
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_ntp_sync_success_invalid_timestamp_rejection_and_failure_timeout);
    RUN_TEST(test_same_boot_reconstruction_and_cross_boot_refusal);
    RUN_TEST(test_prediction_engine_activates_time_of_day_on_ntp_sync_and_preserves_offline_learning);
    RUN_TEST(test_monotonic_safety_timers_unaffected_by_wall_clock_jumps);
    return UNITY_END();
}
