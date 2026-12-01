#include <string.h>
#include <unity.h>

#include "HistoricalPayloads.h"
#include "HistoricalRecord.h"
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
using namespace tankview::fault;
using namespace tankview::timesvc;

void setUp() {}
void tearDown() {}

void test_portable_binary_framing_crc_validation_and_json_summary() {
    HistoricalRecordEnvelope env{};
    env.recordId            = 42U;
    env.sequenceNumber      = 100U;
    env.recordType          = HistoricalRecordType::WATER_LEVEL;
    env.schemaVersion       = 1U;
    env.bootId              = 3U;
    env.monotonicMs         = 123456UL;
    env.wallClockEpochSec   = 0ULL;
    env.timeValidity        = TimeValidity::UNSYNCHRONIZED;
    env.configRevision      = 2U;
    env.calibrationRevision = 5U;
    env.dataQuality         = DataQuality::VALID;
    env.syncEligible        = true;

    PersistedWaterLevelRecord wr{};
    wr.sensorType          = SensorType::PRESSURE_HX710;
    wr.rawValue            = 550000.0f;
    wr.waterLevelPct       = OptionalFloat::some(64.5f);
    wr.measurementValid    = true;
    wr.measurementSource   = MeasurementSource::MEASURED;
    wr.calibrationRevision = 5U;
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS,
                      wr.encode(env.payload, sizeof(env.payload), env.payloadLength));

    uint8_t frame[app_config::STORAGE_MAX_FRAME_BYTES];
    size_t frameLen = 0U;
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, env.encodeFrame(frame, sizeof(frame), frameLen));
    TEST_ASSERT_EQUAL_UINT32(kHistHeaderSize + env.payloadLength + kHistFooterSize, frameLen);

    HistoricalRecordEnvelope dec{};
    size_t consumed = 0U;
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS,
                      HistoricalRecordEnvelope::decodeFrame(frame, frameLen, dec, consumed));
    TEST_ASSERT_EQUAL_UINT32(frameLen, consumed);
    TEST_ASSERT_EQUAL_UINT32(42U, dec.recordId);

    // Flipping any byte must fail CRC32 check
    frame[10] ^= 0x01U;
    TEST_ASSERT_EQUAL(StorageResult::CORRUPTED_RECORD,
                      HistoricalRecordEnvelope::decodeFrame(frame, frameLen, dec, consumed));

    // JSON summary formatting works cleanly without Arduino String heap allocation
    char json[256];
    const size_t n = dec.toJsonSummary(json, sizeof(json));
    TEST_ASSERT_TRUE(n > 30U);
    TEST_ASSERT_NOT_NULL(strstr(json, "\"type\":\"WATER_LEVEL\""));
}

void test_session_float_level_consumption_and_fault_persistence_and_pagination() {
    MockClock         clock;
    MockKeyValueStore kv;
    MockFileSystem    fs;
    TimeService       timeSvc(clock, &kv);
    StorageManager    mgr(kv, fs, clock, timeSvc);
    kv.init();
    timeSvc.init();
    mgr.init();

    // 1. Completed float pumping session + idempotent duplicate protection
    PersistedPumpSession s{};
    s.sessionId                  = 10U;
    s.bootId                     = timeSvc.getBootId();
    s.monotonicDurationSec       = 240UL;
    s.durationKnown              = true;
    s.configuredPrimarySensor    = SensorType::FLOAT_SWITCH;
    s.activeMeasurementSource    = SensorType::FLOAT_SWITCH;
    s.startLevelPct              = OptionalFloat::none();  // Never invented for float!
    s.endLevelPct                = OptionalFloat::none();
    s.startFloatActive           = OptionalBool::some(true);
    s.endFloatActive             = OptionalBool::some(false);
    s.configRevision             = 1U;
    s.calibrationRevision        = 1U;
    s.normalCompletion           = true;
    s.dataQuality                = DataQuality::VALID;
    s.timingLearningEligible     = true;
    s.volumetricLearningEligible = false;

    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, mgr.finalizeDurablePumpSession(s));
    // Re-finalizing same sessionId MUST NOT create a duplicate!
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, mgr.finalizeDurablePumpSession(s));
    TEST_ASSERT_EQUAL_UINT32(1U, mgr.getSessionLog().getValidRecordCount());

    // 2. Float switch transition, water level, consumption observation & fault records
    PersistedFloatTransitionRecord ft{};
    ft.previousState      = false;
    ft.newState           = true;
    ft.role               = FloatSwitchRole::PRIMARY_THRESHOLD;
    ft.controlMode        = FloatControlMode::CABLE_HYSTERESIS;
    ft.timeSincePrevKnown = true;
    ft.timeSincePrevSec   = 3600UL;
    ft.measurementValid   = true;
    ft.observationKind    = FloatObservationKind::FILL_REQUEST_RECEIVED;
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, mgr.enqueueFloatTransition(ft, 1U, 1U, false));

    PersistedWaterLevelRecord wr{};
    wr.sensorType          = SensorType::PRESSURE_HX710;
    wr.waterLevelPct       = OptionalFloat::some(52.0f);
    wr.measurementValid    = true;
    wr.measurementSource   = MeasurementSource::MEASURED;
    wr.calibrationRevision = 2U;
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, mgr.enqueueWaterLevel(wr, 1U, false));

    PersistedConsumptionObservation co{};
    co.sensorType                       = SensorType::PRESSURE_HX710;
    co.observationDurationSec           = 1800UL;
    co.startLevelPct                    = OptionalFloat::some(80.0f);
    co.endLevelPct                      = OptionalFloat::some(70.0f);
    co.startVolumeLiters                = OptionalFloat::some(1600.0f);
    co.endVolumeLiters                  = OptionalFloat::some(1400.0f);
    co.observedNetVolumeReductionLiters = OptionalFloat::some(200.0f);
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, mgr.enqueueConsumptionObservation(co, 1U, 2U, false));

    PersistedFaultRecord fr{};
    fr.faultId         = 1U;
    fr.code            = FaultCode::SENSOR_STALE;
    fr.category        = FaultCategory::SENSOR;
    fr.severity        = FaultSeverity::ERROR;
    fr.confidence      = FaultConfidence::CONFIRMED;
    fr.occurrenceCount = 1U;
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, mgr.enqueueFaultRecord(fr, 1U, false));

    TEST_ASSERT_EQUAL(StorageResult::SUCCESS, mgr.flushPendingWrites());
    TEST_ASSERT_EQUAL_UINT32(1U, mgr.getFloatTransitionLog().getValidRecordCount());
    TEST_ASSERT_EQUAL_UINT32(1U, mgr.getWaterLevelLog().getValidRecordCount());
    TEST_ASSERT_EQUAL_UINT32(1U, mgr.getConsumptionLog().getValidRecordCount());
    TEST_ASSERT_EQUAL_UINT32(1U, mgr.getFaultLog().getValidRecordCount());

    // 3. Bounded pagination from newest
    HistoricalRecordEnvelope page[2];
    size_t got = 0U;
    TEST_ASSERT_EQUAL(StorageResult::SUCCESS,
                      mgr.getFloatTransitionLog().readPageFromNewest(0U, 2U, page, got));
    TEST_ASSERT_EQUAL_UINT32(1U, got);
}

void test_water_level_throttling_file_rotation_and_priority_retention() {
    MockClock         clock;
    MockKeyValueStore kv;
    MockFileSystem    fs(4096UL);  // Small 4 KiB FS to trigger rotation & retention deterministically
    TimeService       timeSvc(clock, &kv);
    StorageManager    mgr(kv, fs, clock, timeSvc);
    kv.init();
    timeSvc.init();

    StorageRetentionPolicy pol = StorageRetentionPolicy::createDefault();
    pol.maxSegmentBytes        = 512UL;
    pol.maxSegmentsPerCategory = 2U;
    pol.maxFsUsagePct          = 70U;
    pol.reservedBytes          = 512UL;
    mgr.init(pol);

    // Smart water-level throttling: skip insignificant periodic readings within interval
    TEST_ASSERT_TRUE(mgr.shouldRecordWaterLevel(50.0f, true, WaterLevelTrigger::PERIODIC, 1000U));
    mgr.markWaterLevelRecorded(50.0f, true, 1000U);
    TEST_ASSERT_FALSE(mgr.shouldRecordWaterLevel(50.5f, true, WaterLevelTrigger::PERIODIC, 5000U));
    TEST_ASSERT_TRUE(mgr.shouldRecordWaterLevel(53.0f, true, WaterLevelTrigger::PERIODIC, 5000U));
    TEST_ASSERT_TRUE(mgr.shouldRecordWaterLevel(50.5f, true, WaterLevelTrigger::PUMP_START, 5000U));

    // Write enough level records to trigger segment rotation + retention pruning
    for (int i = 0; i < 30; ++i) {
        PersistedWaterLevelRecord wr{};
        wr.sensorType          = SensorType::PRESSURE_HX710;
        wr.waterLevelPct       = OptionalFloat::some(static_cast<float>(20 + i));
        wr.measurementValid    = true;
        wr.measurementSource   = MeasurementSource::MEASURED;
        wr.calibrationRevision = 1U;
        mgr.enqueueWaterLevel(wr, 1U, false);
        mgr.flushPendingWrites();
    }
    TEST_ASSERT_TRUE(mgr.getWaterLevelLog().getRotationCount() > 0U);
    TEST_ASSERT_TRUE(fs.usedBytes() <= 4096UL);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_portable_binary_framing_crc_validation_and_json_summary);
    RUN_TEST(test_session_float_level_consumption_and_fault_persistence_and_pagination);
    RUN_TEST(test_water_level_throttling_file_rotation_and_priority_retention);
    return UNITY_END();
}
