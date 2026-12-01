#include <string.h>
#include <unity.h>

#include "BleAdapters.h"
#include "BleProtocol.h"
#include "DeviceIdentity.h"
#include "InterCoreCommunication.h"
#include "MockBoardHal.h"
#include "TelemetryService.h"

using namespace tankview;
using namespace tankview::ble;
using namespace tankview::hal;

void setUp(void) {}
void tearDown(void) {}

void test_protocol_fragmentation_mtu_23_64_247_roundtrip() {
    BleLogicalMessage orig{};
    orig.version = app_config::BLE_PROTOCOL_VERSION;
    orig.msgType = BleMsgType::MSG_COMMAND_REQ;
    orig.subCode = 0U;
    orig.reqId   = 1234U;
    orig.seq     = 56U;
    orig.bodyLen = 180U;
    for (uint16_t i = 0U; i < orig.bodyLen; ++i) {
        orig.body[i] = static_cast<uint8_t>((i * 37U + 11U) & 0xFFU);
    }

    uint8_t logicalBuf[BLE_LOGICAL_HEADER_BYTES + app_config::BLE_MAX_MESSAGE_PAYLOAD_BYTES];
    size_t  logicalLen = 0U;
    TEST_ASSERT_TRUE(encodeLogicalMessage(orig, logicalBuf, sizeof(logicalBuf), logicalLen));

    const uint16_t mtus[3] = {23U, 64U, 247U};
    for (size_t m = 0U; m < 3U; ++m) {
        const uint16_t mtu       = mtus[m];
        const uint8_t  fragCount = computeFragmentCount(logicalLen, mtu);
        TEST_ASSERT_GREATER_THAN_UINT8(0U, fragCount);
        if (mtu == 23U) {
            TEST_ASSERT_GREATER_THAN_UINT8(10U, fragCount);
        } else if (mtu == 247U) {
            TEST_ASSERT_EQUAL_UINT8(1U, fragCount);
        }

        BleReassembler reasm;
        BleLogicalMessage out{};
        bool complete = false;
        uint8_t frameBuf[256];
        for (uint8_t f = 0U; f < fragCount; ++f) {
            size_t frameLen = 0U;
            TEST_ASSERT_TRUE(buildFragmentFrame(app_config::BLE_PROTOCOL_VERSION, 77U, false, mtu,
                                                logicalBuf, logicalLen, f, frameBuf,
                                                sizeof(frameBuf), frameLen));
            TEST_ASSERT_LESS_OR_EQUAL_UINT32(mtu - BLE_ATT_OVERHEAD_BYTES, frameLen);
            const BleErrorCode rc = reasm.pushFragment(frameBuf, frameLen, 1000UL + f * 10UL,
                                                       complete, out);
            TEST_ASSERT_EQUAL(BleErrorCode::ERR_OK, rc);
        }
        TEST_ASSERT_TRUE(complete);
        TEST_ASSERT_EQUAL(orig.msgType, out.msgType);
        TEST_ASSERT_EQUAL_UINT16(orig.reqId, out.reqId);
        TEST_ASSERT_EQUAL_UINT16(orig.seq, out.seq);
        TEST_ASSERT_EQUAL_UINT16(orig.bodyLen, out.bodyLen);
        TEST_ASSERT_EQUAL_UINT8_ARRAY(orig.body, out.body, orig.bodyLen);
    }
}

void test_protocol_rejects_malformed_duplicate_bad_version_and_timeout() {
    BleLogicalMessage orig{};
    orig.version = app_config::BLE_PROTOCOL_VERSION;
    orig.msgType = BleMsgType::MSG_CONFIG_GET_REQ;
    orig.reqId   = 9U;
    orig.seq     = 2U;
    orig.bodyLen = 40U;
    memset(orig.body, 0xAB, orig.bodyLen);

    uint8_t logicalBuf[128];
    size_t  logicalLen = 0U;
    TEST_ASSERT_TRUE(encodeLogicalMessage(orig, logicalBuf, sizeof(logicalBuf), logicalLen));

    uint8_t f0[32], f1[32];
    size_t  l0 = 0U, l1 = 0U;
    TEST_ASSERT_TRUE(buildFragmentFrame(1U, 10U, false, 23U, logicalBuf, logicalLen, 0U, f0,
                                        sizeof(f0), l0));
    TEST_ASSERT_TRUE(buildFragmentFrame(1U, 10U, false, 23U, logicalBuf, logicalLen, 1U, f1,
                                        sizeof(f1), l1));

    BleReassembler reasm;
    BleLogicalMessage out{};
    bool complete = false;

    // 1. Out-of-order fragment 1 before fragment 0 rejected
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_BAD_FRAGMENT,
                      reasm.pushFragment(f1, l1, 100UL, complete, out));

    // 2. Unsupported protocol version rejected
    f0[0] = 99U;
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_UNSUPPORTED_VERSION,
                      reasm.pushFragment(f0, l0, 100UL, complete, out));
    f0[0] = 1U;

    // 3. Duplicate fragment 0 rejected
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_OK, reasm.pushFragment(f0, l0, 100UL, complete, out));
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_BAD_FRAGMENT,
                      reasm.pushFragment(f0, l0, 120UL, complete, out));

    // 4. Reassembly timeout clears partial state cleanly
    TEST_ASSERT_EQUAL(BleErrorCode::ERR_OK, reasm.pushFragment(f0, l0, 200UL, complete, out));
    TEST_ASSERT_TRUE(reasm.isInProgress());
    reasm.checkTimeout(200UL + app_config::BLE_REASSEMBLY_TIMEOUT_MS + 1UL);
    TEST_ASSERT_FALSE(reasm.isInProgress());
    TEST_ASSERT_EQUAL_UINT32(1UL, reasm.getTimeoutCount());
}

void test_float_switch_telemetry_never_fabricates_percentage() {
    MockClock clk;
    tasks::InterCoreHub hub;
    hub.init();
    identity::DeviceIdentityService id;
    const uint8_t mac[6] = {0xAA, 0xBB, 0xCC, 0x8F, 0x32, 0xA1};
    id.init(mac);

    tasks::ControlStateSnapshot cs{};
    cs.snapshotSequence                      = 5UL;
    cs.configRevision                        = 3UL;
    cs.liveObs.activeSensorType              = sensors::SensorType::FLOAT_SWITCH;
    cs.liveObs.isFloatOnly                   = true;
    cs.liveObs.directMeasurementValid        = true;
    cs.liveObs.hasLevelPct                   = true;   // Even if set erroneously, float must NOT emit %!
    cs.liveObs.measuredLevelPct              = 85.0f;
    cs.liveObs.highLevelSafetyActive         = true;
    cs.pumpTelemetry.configuredPrimarySensor = sensors::SensorType::FLOAT_SWITCH;
    hub.publishControlSnapshot(cs);

    telemetry::TelemetryService tele(clk, hub, id);
    tele.refresh();

    BleServiceDependencies deps{};
    deps.clock     = &clk;
    deps.identity  = &id;
    deps.telemetry = &tele;

    BleTelemetryAdapter adapter(deps);
    BleLogicalMessage   msg{};
    TEST_ASSERT_TRUE(adapter.encodeLiveTelemetry(1U, msg));

    ByteReader r(msg.body, msg.bodyLen);
    uint8_t  primary = 0U, secondary = 0U, health = 0U, sourceTag = 0U, floatState = 0U;
    uint16_t levelDeci = 0U, uncDeci = 0U;
    uint32_t volDeci = 0UL;
    TEST_ASSERT_TRUE(r.readU8(primary));
    TEST_ASSERT_TRUE(r.readU8(secondary));
    TEST_ASSERT_TRUE(r.readU8(health));
    TEST_ASSERT_TRUE(r.readU8(sourceTag));
    TEST_ASSERT_TRUE(r.readU16(levelDeci));
    TEST_ASSERT_TRUE(r.readU32(volDeci));
    TEST_ASSERT_TRUE(r.readU16(uncDeci));
    TEST_ASSERT_TRUE(r.readU8(floatState));

    TEST_ASSERT_EQUAL_UINT16(BLE_UNKNOWN_U16, levelDeci);
    TEST_ASSERT_EQUAL_UINT32(BLE_UNKNOWN_U32, volDeci);
    TEST_ASSERT_EQUAL_UINT8(1U, sourceTag);   // MEASURED
    TEST_ASSERT_EQUAL_UINT8(2U, floatState);  // HIGH_FULL
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_protocol_fragmentation_mtu_23_64_247_roundtrip);
    RUN_TEST(test_protocol_rejects_malformed_duplicate_bad_version_and_timeout);
    RUN_TEST(test_float_switch_telemetry_never_fabricates_percentage);
    return UNITY_END();
}
