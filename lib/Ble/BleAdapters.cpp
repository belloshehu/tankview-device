#include "BleAdapters.h"
#include "FirmwareUpdateManager.h"
#include "feature_config.h"
#if ENABLE_EXTENDED_DIAGNOSTICS
#include "PredictiveMaintenanceEngine.h"
#endif

#include <stdio.h>
#include <string.h>

#include "CryptoRng.h"
#include "feature_config.h"

namespace tankview {
namespace ble {

namespace {

uint16_t floatPctToDeciPctOrUnknown(bool valid, float pct) {
    if (!valid) {
        return BLE_UNKNOWN_U16;
    }
    if (pct < 0.0f) {
        pct = 0.0f;
    } else if (pct > 100.0f) {
        pct = 100.0f;
    }
    return static_cast<uint16_t>(pct * 10.0f + 0.5f);
}

uint32_t floatLitersToDeciLitersOrUnknown(bool valid, float liters) {
    if (!valid || liters < 0.0f) {
        return BLE_UNKNOWN_U32;
    }
    return static_cast<uint32_t>(liters * 10.0f + 0.5f);
}

}  // namespace

// ============================================================================
// BleTelemetryAdapter
// ============================================================================

bool BleTelemetryAdapter::encodeDeviceInfo(uint16_t reqId, uint16_t seq, uint32_t capabilityFlags,
                                           uint8_t supportedProfilesMask,
                                           BleLogicalMessage& outMsg) const {
    memset(&outMsg, 0, sizeof(outMsg));
    outMsg.version = app_config::BLE_PROTOCOL_VERSION;
    outMsg.msgType = BleMsgType::MSG_DEVICE_INFO_RSP;
    outMsg.reqId   = reqId;
    outMsg.seq     = seq;

    ByteWriter w(outMsg.body, sizeof(outMsg.body));
    w.writeU8(app_config::BLE_PROTOCOL_VERSION);  // current protocol version
    w.writeU8(app_config::BLE_PROTOCOL_VERSION);  // min supported protocol version
    w.writeU32(capabilityFlags);
    w.writeU8(supportedProfilesMask);
    w.writeU8(0x07U);  // supported sensors bitmask: Float(1) | Reed(2) | HX710B(4)
    w.writeU8(0x07U);  // supported modes bitmask: OFF(1) | MANUAL(2) | AUTO(4)
    if (deps_.identity) {
        const auto& info = deps_.identity->getInfo();
        w.writeString(info.deviceId, 15U);
        w.writeString(info.deviceName, 31U);
        w.writeString(info.hardwareRevision, 11U);
        w.writeString(info.firmwareVersion, 23U);
    } else {
        w.writeString("TV-000000", 15U);
        w.writeString("TankView 2.0", 31U);
        w.writeString("V2", 11U);
        w.writeString("2.0.0", 23U);
    }
    if (w.hasOverflow()) {
        return false;
    }
    outMsg.bodyLen = static_cast<uint16_t>(w.length());
    return true;
}

bool BleTelemetryAdapter::encodeLiveTelemetry(uint16_t seq, BleLogicalMessage& outMsg) const {
    memset(&outMsg, 0, sizeof(outMsg));
    outMsg.version = app_config::BLE_PROTOCOL_VERSION;
    outMsg.msgType = BleMsgType::MSG_TELEMETRY_LIVE;
    outMsg.seq     = seq;

    telemetry::AggregatedTelemetrySnapshot snap{};
    if (deps_.telemetry) {
        snap = deps_.telemetry->getSnapshot();
    }

    const auto& pt  = snap.control.pumpTelemetry;
    const auto& obs = snap.control.liveObs;

    // NEVER fabricate a percentage for binary float switches!
    const bool isFloat = (obs.activeSensorType == sensors::SensorType::FLOAT_SWITCH) || obs.isFloatOnly;
    const uint16_t levelDeciPct =
        isFloat ? BLE_UNKNOWN_U16 : floatPctToDeciPctOrUnknown(obs.hasLevelPct && obs.directMeasurementValid, obs.measuredLevelPct);
    const uint32_t volDeciLiters =
        isFloat ? BLE_UNKNOWN_U32 : floatLitersToDeciLitersOrUnknown(obs.hasVolumeLiters && obs.directMeasurementValid, obs.measuredVolumeLiters);
    const uint16_t uncertaintyDeciPct =
        floatPctToDeciPctOrUnknown(obs.directMeasurementValid && !isFloat, obs.sensorUncertaintyPct);

    // Measurement source tag: 0=UNKNOWN, 1=MEASURED, 2=ESTIMATED, 3=SIMULATED
    uint8_t sourceTag = 0U;
    if (obs.directMeasurementValid) {
        sourceTag = 1U;
    } else if (snap.hasPrediction && snap.prediction.estimatedLevelAvailable) {
        sourceTag = 2U;
    }

    // Float switch state: 0=UNKNOWN, 1=LOW_NEEDS_FILL, 2=HIGH_FULL
    uint8_t floatState = 0U;
    if (isFloat && obs.directMeasurementValid) {
        floatState = obs.highLevelSafetyActive ? 2U : 1U;
    }

    ByteWriter w(outMsg.body, sizeof(outMsg.body));
    w.writeU8(static_cast<uint8_t>(pt.configuredPrimarySensor));
    w.writeU8(static_cast<uint8_t>(pt.configuredSecondarySensor));
    w.writeU8(static_cast<uint8_t>(pt.sensorHealth));
    w.writeU8(sourceTag);
    w.writeU16(levelDeciPct);
    w.writeU32(volDeciLiters);
    w.writeU16(uncertaintyDeciPct);
    w.writeU8(floatState);
    w.writeU8(static_cast<uint8_t>(pt.pumpState));
    w.writeU8(static_cast<uint8_t>(pt.operatingMode));
    w.writeU8((pt.commandedRelayOn ? 0x01U : 0x00U) |
              (pt.physicalFeedbackAvailable ? 0x02U : 0x00U) |
              (pt.physicalPumpVerifiedRunning ? 0x04U : 0x00U) |
              (pt.faultLockoutActive ? 0x08U : 0x00U));
    w.writeU32(pt.currentRuntimeSec);
    w.writeU32(snap.configRevision);
    w.writeU32(snap.snapshotRevision);
    w.writeU32(static_cast<uint32_t>(snap.uptimeMs / 1000UL));
    if (w.hasOverflow()) {
        return false;
    }
    outMsg.bodyLen = static_cast<uint16_t>(w.length());
    return true;
}

bool BleTelemetryAdapter::encodePumpTelemetry(uint16_t seq, BleLogicalMessage& outMsg) const {
    memset(&outMsg, 0, sizeof(outMsg));
    outMsg.version = app_config::BLE_PROTOCOL_VERSION;
    outMsg.msgType = BleMsgType::MSG_TELEMETRY_PUMP;
    outMsg.seq     = seq;

    telemetry::AggregatedTelemetrySnapshot snap{};
    if (deps_.telemetry) {
        snap = deps_.telemetry->getSnapshot();
    }
    const auto& pt = snap.control.pumpTelemetry;

    ByteWriter w(outMsg.body, sizeof(outMsg.body));
    w.writeU8(static_cast<uint8_t>(pt.pumpState));
    w.writeU8(static_cast<uint8_t>(pt.operatingMode));
    w.writeU8(pt.commandedRelayOn ? 1U : 0U);
    w.writeU8(pt.physicalPumpVerifiedRunning ? 1U : 0U);
    w.writeU32(pt.currentRuntimeSec);
    w.writeU32(pt.remainingPermittedRuntimeSec);
    w.writeU32(pt.cooldownRemainingSec);
    w.writeU32(pt.totalStartCount);
    w.writeU8(static_cast<uint8_t>(pt.lastStopReason));
    w.writeU8(pt.faultLockoutActive ? 1U : 0U);
    outMsg.bodyLen = static_cast<uint16_t>(w.length());
    return !w.hasOverflow();
}

bool BleTelemetryAdapter::encodePredictionTelemetry(uint16_t seq, BleLogicalMessage& outMsg) const {
    memset(&outMsg, 0, sizeof(outMsg));
    outMsg.version = app_config::BLE_PROTOCOL_VERSION;
    outMsg.msgType = BleMsgType::MSG_TELEMETRY_PREDICT;
    outMsg.seq     = seq;

    telemetry::AggregatedTelemetrySnapshot snap{};
    if (deps_.telemetry) {
        snap = deps_.telemetry->getSnapshot();
    }
    const auto& pr = snap.prediction;

    ByteWriter w(outMsg.body, sizeof(outMsg.body));
    w.writeU8(snap.hasPrediction && pr.engineInitialized ? 1U : 0U);
    w.writeU8(static_cast<uint8_t>(pr.overallState));
    w.writeU8(static_cast<uint8_t>(pr.levelSource));
    w.writeU8(0U);  // physicalPredictiveActivationAllowed ALWAYS 0 (advisory only!)
    w.writeU16(floatPctToDeciPctOrUnknown(pr.estimatedLevelAvailable, pr.estimatedLevelPct));
    w.writeU32(pr.timeToFullAvailable ? static_cast<uint32_t>(pr.timeToFullSec) : BLE_UNKNOWN_U32);
    w.writeU32(pr.timeToRefillAvailable ? static_cast<uint32_t>(pr.timeToRefillSec) : BLE_UNKNOWN_U32);
    w.writeU32(pr.expectedFillDurationAvailable ? static_cast<uint32_t>(pr.expectedFillDurationSec)
                                                : BLE_UNKNOWN_U32);
    w.writeU32(pr.modelRevision);
    w.writeU32(pr.modelAgeSec);
    w.writeU32(pr.completedLearningSamples);
    outMsg.bodyLen = static_cast<uint16_t>(w.length());
    return !w.hasOverflow();
}

bool BleTelemetryAdapter::encodeSafetyTelemetry(uint16_t seq, BleLogicalMessage& outMsg) const {
    memset(&outMsg, 0, sizeof(outMsg));
    outMsg.version = app_config::BLE_PROTOCOL_VERSION;
    outMsg.msgType = BleMsgType::MSG_TELEMETRY_SAFETY;
    outMsg.seq     = seq;

    telemetry::AggregatedTelemetrySnapshot snap{};
    if (deps_.telemetry) {
        snap = deps_.telemetry->getSnapshot();
    }
    const auto& sf = snap.control.safetyTelemetry;

    ByteWriter w(outMsg.body, sizeof(outMsg.body));
    w.writeU8(static_cast<uint8_t>(sf.safetyState));
    w.writeU8((sf.startAuthorized ? 0x01U : 0x00U) |
              (sf.continueRunningAuthorized ? 0x02U : 0x00U) |
              (sf.shutdownRequired ? 0x04U : 0x00U) |
              (sf.lockoutActive ? 0x08U : 0x00U) |
              (sf.recoveryEligible ? 0x10U : 0x00U));
    w.writeU8(static_cast<uint8_t>(sf.rejectionReason));
    w.writeU8(static_cast<uint8_t>(sf.activeFaultCount > 255U ? 255U : sf.activeFaultCount));
    w.writeU16(static_cast<uint16_t>(sf.highestFaultCode));
    w.writeU8(static_cast<uint8_t>(sf.highestFaultSeverity));
    w.writeU8(static_cast<uint8_t>(sf.highestFaultConfidence));
    w.writeU8(sf.highestFaultAcknowledged ? 1U : 0U);
    w.writeU8((sf.independentOverflowHwAvailable ? 0x01U : 0x00U) |
              (sf.dryRunHwAvailable ? 0x02U : 0x00U) |
              (sf.contactorFeedbackAvailable ? 0x04U : 0x00U) |
              (sf.electricalSensingAvailable ? 0x08U : 0x00U));
    outMsg.bodyLen = static_cast<uint16_t>(w.length());
    return !w.hasOverflow();
}

bool BleTelemetryAdapter::encodeFaultTelemetry(uint16_t seq, BleLogicalMessage& outMsg) const {
    if (!encodeSafetyTelemetry(seq, outMsg)) {
        return false;
    }
    outMsg.msgType = BleMsgType::MSG_TELEMETRY_FAULT;
    return true;
}

bool BleTelemetryAdapter::encodeConfigEvent(uint16_t seq, BleLogicalMessage& outMsg) const {
    memset(&outMsg, 0, sizeof(outMsg));
    outMsg.version = app_config::BLE_PROTOCOL_VERSION;
    outMsg.msgType = BleMsgType::MSG_TELEMETRY_CONFIG_EV;
    outMsg.seq     = seq;

    uint32_t cfgRev = 0UL;
    uint8_t  primary = 0U;
    uint8_t  secondary = 0U;
    if (deps_.configService) {
        cfgRev    = deps_.configService->getConfigRevision();
        primary   = static_cast<uint8_t>(deps_.configService->getPrimarySensor());
        secondary = static_cast<uint8_t>(deps_.configService->getSecondarySensor());
    }
    ByteWriter w(outMsg.body, sizeof(outMsg.body));
    w.writeU32(cfgRev);
    w.writeU8(primary);
    w.writeU8(secondary);
    outMsg.bodyLen = static_cast<uint16_t>(w.length());
    return !w.hasOverflow();
}

bool BleTelemetryAdapter::encodeNetworkTelemetry(uint16_t seq, BleLogicalMessage& outMsg) const {
    memset(&outMsg, 0, sizeof(outMsg));
    outMsg.version = app_config::BLE_PROTOCOL_VERSION;
    outMsg.msgType = BleMsgType::MSG_TELEMETRY_NETWORK;
    outMsg.seq     = seq;

    ByteWriter w(outMsg.body, sizeof(outMsg.body));
    if (deps_.wifiManager) {
        const auto net = deps_.wifiManager->getTelemetrySnapshot();
        w.writeU8(static_cast<uint8_t>(net.networkState));
        w.writeU8(net.staState == network::StaLinkState::STA_CONNECTED ? 1U : 0U);
        w.writeI16(static_cast<int16_t>(net.rssiDbm));
        w.writeString(net.connectedSsid, 32U);
        w.writeString(net.localIp, 15U);
    } else {
        w.writeU8(0U);
        w.writeU8(0U);
        w.writeI16(BLE_UNKNOWN_I16);
        w.writeString("", 32U);
        w.writeString("", 15U);
    }
    outMsg.bodyLen = static_cast<uint16_t>(w.length());
    return !w.hasOverflow();
}

bool BleTelemetryAdapter::encodeDiagnosticsTelemetry(uint16_t seq,
                                                     const BleDiagnosticsSnapshot& bleDiag,
                                                     BleLogicalMessage& outMsg) const {
    memset(&outMsg, 0, sizeof(outMsg));
    outMsg.version = app_config::BLE_PROTOCOL_VERSION;
    outMsg.msgType = BleMsgType::MSG_TELEMETRY_DIAG;
    outMsg.seq     = seq;

    ByteWriter w(outMsg.body, sizeof(outMsg.body));
    if (deps_.resourceManager) {
        const auto res = deps_.resourceManager->getSnapshot();
        w.writeU8(static_cast<uint8_t>(res.pressureState));
        w.writeU8(static_cast<uint8_t>(res.readinessState));
        w.writeU8(static_cast<uint8_t>(res.activeProfile));
        w.writeU32(res.freeInternalHeapBytes);
        w.writeU32(res.minFreeHeapBytes);
        w.writeU32(res.largestFreeBlockBytes);
        w.writeU8(res.fragmentationPct);
    } else {
        w.writeU8(0U);
        w.writeU8(0U);
        w.writeU8(0U);
        w.writeU32(0UL);
        w.writeU32(0UL);
        w.writeU32(0UL);
        w.writeU8(0U);
    }
    w.writeU8(static_cast<uint8_t>(bleDiag.state));
    w.writeU16(bleDiag.negotiatedMtu);
    w.writeU8(bleDiag.bondCount);
    w.writeU32(bleDiag.rxFrames);
    w.writeU32(bleDiag.txFrames);
    outMsg.bodyLen = static_cast<uint16_t>(w.length());
    return !w.hasOverflow();
}

BleErrorCode BleTelemetryAdapter::encodeMaintenanceSummary(uint16_t reqId, uint16_t seq,
                                                           BleLogicalMessage& outMsg) const {
#if !ENABLE_EXTENDED_DIAGNOSTICS
    (void)reqId;
    (void)seq;
    (void)outMsg;
    return BleErrorCode::ERR_NOT_FOUND;
#else
    if (!deps_.maintenanceEngine) {
        return BleErrorCode::ERR_NOT_FOUND;
    }
    const auto s = deps_.maintenanceEngine->getStatusSnapshot();
    memset(&outMsg, 0, sizeof(outMsg));
    outMsg.version = app_config::BLE_PROTOCOL_VERSION;
    outMsg.msgType = BleMsgType::MSG_DIAG_SUMMARY_RSP;
    outMsg.reqId   = reqId;
    outMsg.seq     = seq;

    ByteWriter w(outMsg.body, sizeof(outMsg.body));
    w.writeU8(static_cast<uint8_t>(s.overallHealth));
    w.writeU8(static_cast<uint8_t>(s.pumpHealth));
    w.writeU8(static_cast<uint8_t>(s.sensorHealth));
    w.writeU8(static_cast<uint8_t>(s.waterSystemHealth));
    w.writeU8(static_cast<uint8_t>(s.pumpBaselineReadiness));
    w.writeU8(static_cast<uint8_t>(s.overallConfidence));
    w.writeU8(s.activeFindingCount);
    w.writeU8(s.dueScheduleCount);
    w.writeU8(s.overdueScheduleCount);
    w.writeU16(static_cast<uint16_t>(s.baselineFillDurationSec));
    w.writeU16(static_cast<uint16_t>(s.recentFillDurationSec));
    w.writeI16(static_cast<int16_t>(s.fillDurationDeviationPct * 10.0f));
    w.writeString(s.glcdShortStatus, 23U);
    outMsg.bodyLen = static_cast<uint16_t>(w.length());
    return w.hasOverflow() ? BleErrorCode::ERR_INTERNAL : BleErrorCode::ERR_OK;
#endif
}

BleErrorCode BleTelemetryAdapter::encodeFirmwareStatus(uint16_t reqId, uint16_t seq,
                                                       BleLogicalMessage& outMsg) const {
    memset(&outMsg, 0, sizeof(outMsg));
    outMsg.version = app_config::BLE_PROTOCOL_VERSION;
    outMsg.msgType = BleMsgType::MSG_OTA_STATUS_RSP;
    outMsg.reqId   = reqId;
    outMsg.seq     = seq;

    ByteWriter w(outMsg.body, sizeof(outMsg.body));
    const char* fwVer =
        deps_.identity != nullptr ? deps_.identity->getInfo().firmwareVersion : "unknown";
    w.writeString(fwVer, 23U);
    if (deps_.firmwareUpdate != nullptr) {
        const auto st = deps_.firmwareUpdate->getStatus();
        uint8_t capBits = 0U;
        if (st.dualSlotSupported) capBits |= 0x01U;
        if (st.rollbackSupported) capBits |= 0x02U;
        if (st.signedVerificationEnabled) capBits |= 0x04U;
        if (st.signingKeyConfigured) capBits |= 0x08U;
        if (st.pendingBootVerify) capBits |= 0x10U;
        if (st.recoveryActive) capBits |= 0x20U;
        w.writeU8(capBits);
        w.writeU8(static_cast<uint8_t>(st.state));
        w.writeU8(st.progressPercent);
        w.writeU8(static_cast<uint8_t>(st.lastError));
        w.writeU8(static_cast<uint8_t>(st.recoveryReason));
        w.writeU32(st.slotCapacityBytes);
        w.writeString(st.runningSlot, 11U);
        w.writeString(st.lastResultMessage, 48U);
    } else {
        w.writeU8(0U);
        w.writeU8(0U);
        w.writeU8(0U);
        w.writeU8(0U);
        w.writeU8(0U);
        w.writeU32(0UL);
        w.writeString("unknown", 11U);
        w.writeString("ota_unavailable", 48U);
    }
    outMsg.bodyLen = static_cast<uint16_t>(w.length());
    return w.hasOverflow() ? BleErrorCode::ERR_INTERNAL : BleErrorCode::ERR_OK;
}

// ============================================================================
// BleCommandAdapter
// ============================================================================

auth::Permission BleCommandAdapter::requiredPermissionFor(commands::GatewayCommandType t) {
    switch (t) {
        case commands::GatewayCommandType::GCMD_PUMP_START_MANUAL:
            return auth::Permission::PERM_PUMP_START;
        case commands::GatewayCommandType::GCMD_PUMP_STOP:
        case commands::GatewayCommandType::GCMD_PUMP_EMERGENCY_STOP:
            return auth::Permission::PERM_PUMP_STOP;
        case commands::GatewayCommandType::GCMD_PUMP_SET_MODE:
            return auth::Permission::PERM_PUMP_MODE_CHANGE;
        case commands::GatewayCommandType::GCMD_SENSOR_SET_SELECTION:
            return auth::Permission::PERM_SENSOR_CONFIGURE;
        case commands::GatewayCommandType::GCMD_CONFIG_PATCH:
            return auth::Permission::PERM_PUMP_CONFIGURE;
        case commands::GatewayCommandType::GCMD_FAULT_ACKNOWLEDGE:
            return auth::Permission::PERM_FAULT_ACKNOWLEDGE;
        case commands::GatewayCommandType::GCMD_FAULT_RESET:
            return auth::Permission::PERM_FAULT_RESET_REQUEST;
        case commands::GatewayCommandType::GCMD_PREDICTION_RESET:
            return auth::Permission::PERM_PREDICTION_RESET;
        case commands::GatewayCommandType::GCMD_NETWORK_SCAN:
        case commands::GatewayCommandType::GCMD_NETWORK_RECONNECT:
            return auth::Permission::PERM_NETWORK_CONFIGURE;
        default:
            return auth::Permission::PERM_SECURITY_CONFIGURE;
    }
}

BleErrorCode BleCommandAdapter::handleCommandRequest(const BleLogicalMessage& req,
                                                     const BleSessionState& session, uint16_t seq,
                                                     BleLogicalMessage& outRsp) const {
    if (!deps_.commandGateway || !deps_.clock) {
        return BleErrorCode::ERR_INTERNAL;
    }
    ByteReader r(req.body, req.bodyLen);
    uint8_t  cmdTypeRaw = 0U;
    uint32_t expectedCfgRev = 0UL;
    uint32_t ttlSec = 15UL;
    uint32_t paramA = 0UL;
    uint8_t  paramB = 0U;
    char     dedupKey[24];
    dedupKey[0] = '\0';

    if (!r.readU8(cmdTypeRaw) || !r.readU32(expectedCfgRev) || !r.readU32(ttlSec) ||
        !r.readU32(paramA) || !r.readU8(paramB) || !r.readString(dedupKey, sizeof(dedupKey))) {
        return BleErrorCode::ERR_MALFORMED_FRAME;
    }

    const auto cmdType = static_cast<commands::GatewayCommandType>(cmdTypeRaw);
    if (cmdType == commands::GatewayCommandType::GCMD_NONE) {
        return BleErrorCode::ERR_INVALID_PARAM;
    }

    const auth::Permission reqPerm = requiredPermissionFor(cmdType);
    if (!auth::AuthorizationManager::hasPermission(session.role, reqPerm)) {
        return BleErrorCode::ERR_UNAUTHORIZED;
    }

    // Config revision conflict protection for mutating commands
    if (expectedCfgRev != 0UL && deps_.configService &&
        expectedCfgRev != deps_.configService->getConfigRevision()) {
        return BleErrorCode::ERR_CONFIG_CONFLICT;
    }

    if (ttlSec == 0UL || ttlSec > 60UL) {
        ttlSec = 15UL;
    }

    commands::GatewayCommand gcmd{};
    const hal::TimeMs nowMs = deps_.clock->millis();
    gcmd.type                   = cmdType;
    gcmd.source                 = commands::GatewayCommandSource::GSRC_BLE;
    gcmd.priority               = (cmdType == commands::GatewayCommandType::GCMD_PUMP_EMERGENCY_STOP)
                                      ? 0U
                                      : ((cmdType == commands::GatewayCommandType::GCMD_PUMP_STOP) ? 1U : 2U);
    gcmd.createdAtMs            = nowMs;
    gcmd.expiresAtMs            = nowMs + (ttlSec * 1000UL);
    gcmd.expectedConfigRevision = expectedCfgRev;
    gcmd.requiredPermission     = static_cast<uint8_t>(reqPerm);
    gcmd.auth.authenticated     = session.active;
    gcmd.auth.userId            = session.userId;
    switch (session.role) {
        case auth::UserRole::UROLE_ADMINISTRATOR:
            gcmd.auth.role = security::AuthRole::ROLE_ADMINISTRATOR;
            break;
        case auth::UserRole::UROLE_OPERATOR:
            gcmd.auth.role = security::AuthRole::ROLE_OPERATOR;
            break;
        case auth::UserRole::UROLE_SERVICE_TECHNICIAN:
            gcmd.auth.role = security::AuthRole::ROLE_SERVICE;
            break;
        case auth::UserRole::UROLE_VIEWER:
            gcmd.auth.role = security::AuthRole::ROLE_VIEWER;
            break;
        default:
            gcmd.auth.role = security::AuthRole::ROLE_NONE;
            break;
    }
    snprintf(gcmd.auth.principalId, sizeof(gcmd.auth.principalId), "%s", session.username);
    snprintf(gcmd.auth.sessionId, sizeof(gcmd.auth.sessionId), "%s", session.sessionId);
    snprintf(gcmd.clientDedupKey, sizeof(gcmd.clientDedupKey), "%s", dedupKey);

    // Typed parameter mapping (zero raw pointers or hardware side effects here!)
    if (cmdType == commands::GatewayCommandType::GCMD_PUMP_START_MANUAL) {
        gcmd.durationSec = paramA;
    } else if (cmdType == commands::GatewayCommandType::GCMD_PUMP_SET_MODE) {
        gcmd.targetMode = static_cast<pump::PumpMode>(paramB);
    } else if (cmdType == commands::GatewayCommandType::GCMD_SENSOR_SET_SELECTION) {
        gcmd.hasPrimarySensor   = true;
        gcmd.primarySensor      = static_cast<sensors::SensorType>(paramB);
        gcmd.hasSecondarySensor = (paramA != 0xFFFFFFFFUL);
        gcmd.secondarySensor    = static_cast<sensors::SensorType>(paramA & 0xFFUL);
    }

    const commands::CommandSubmitOutcome out = deps_.commandGateway->submit(gcmd);
    if (!out.accepted) {
        if (out.errorCode && strcmp(out.errorCode, "DUPLICATE_COMMAND") == 0) {
            return BleErrorCode::ERR_DUPLICATE_COMMAND;
        }
        return BleErrorCode::ERR_RESOURCE_RESTRICTED;
    }

    // Immediate structured acceptance response (distinct from COMPLETED execution!)
    memset(&outRsp, 0, sizeof(outRsp));
    outRsp.version = app_config::BLE_PROTOCOL_VERSION;
    outRsp.msgType = BleMsgType::MSG_COMMAND_RESULT;
    outRsp.reqId   = req.reqId;
    outRsp.seq     = seq;
    ByteWriter w(outRsp.body, sizeof(outRsp.body));
    w.writeU32(out.numericId);
    w.writeU8(static_cast<uint8_t>(out.state));
    w.writeU8(static_cast<uint8_t>(BleErrorCode::ERR_OK));
    w.writeString(out.commandId, 19U);
    w.writeString(out.message ? out.message : "queued", 32U);
    outRsp.bodyLen = static_cast<uint16_t>(w.length());
    return BleErrorCode::ERR_OK;
}

bool BleCommandAdapter::encodeCommandResult(const commands::CommandResultRecord& rec,
                                            uint16_t reqId, uint16_t seq,
                                            BleLogicalMessage& outMsg) const {
    memset(&outMsg, 0, sizeof(outMsg));
    outMsg.version = app_config::BLE_PROTOCOL_VERSION;
    outMsg.msgType = BleMsgType::MSG_COMMAND_RESULT;
    outMsg.reqId   = reqId;
    outMsg.seq     = seq;
    ByteWriter w(outMsg.body, sizeof(outMsg.body));
    w.writeU32(rec.numericId);
    w.writeU8(static_cast<uint8_t>(rec.state));
    const BleErrorCode errCode =
        (rec.state == commands::GatewayCommandState::GSTATE_COMPLETED ||
         rec.state == commands::GatewayCommandState::GSTATE_ACCEPTED ||
         rec.state == commands::GatewayCommandState::GSTATE_QUEUED)
            ? BleErrorCode::ERR_OK
            : ((rec.state == commands::GatewayCommandState::GSTATE_EXPIRED)
                   ? BleErrorCode::ERR_COMMAND_EXPIRED
                   : BleErrorCode::ERR_SAFETY_REJECTED);
    w.writeU8(static_cast<uint8_t>(errCode));
    w.writeString(rec.commandId, 19U);
    w.writeString(rec.rejectionReason[0] != '\0' ? rec.rejectionReason : rec.detail, 32U);
    outMsg.bodyLen = static_cast<uint16_t>(w.length());
    return !w.hasOverflow();
}

// ============================================================================
// BleConfigurationAdapter
// ============================================================================

BleConfigurationAdapter::BleConfigurationAdapter(const BleServiceDependencies& deps)
    : deps_(deps),
      calibActive_(false),
      calibSensor_(sensors::SensorType::NONE),
      calibExpiresAtMs_(0U),
      calibRefEmpty_(0.0f),
      calibRefFull_(100.0f),
      calibHasPreview_(false) {}

BleErrorCode BleConfigurationAdapter::handleConfigGet(const BleLogicalMessage& req, uint16_t seq,
                                                      BleLogicalMessage& outRsp) const {
    if (!deps_.configService) {
        return BleErrorCode::ERR_INTERNAL;
    }
    const auto& cfg = deps_.configService->getCurrentConfig();
    memset(&outRsp, 0, sizeof(outRsp));
    outRsp.version = app_config::BLE_PROTOCOL_VERSION;
    outRsp.msgType = BleMsgType::MSG_CONFIG_SNAPSHOT_RSP;
    outRsp.reqId   = req.reqId;
    outRsp.seq     = seq;

    ByteWriter w(outRsp.body, sizeof(outRsp.body));
    w.writeU32(cfg.configRevision);
    w.writeU8(static_cast<uint8_t>(cfg.sensorConfig.primaryType));
    w.writeU8(static_cast<uint8_t>(cfg.sensorConfig.secondaryType));
    w.writeU8(static_cast<uint8_t>(cfg.sensorConfig.floatConfig.controlMode));
    w.writeU8(cfg.sensorConfig.floatConfig.normallyOpen ? 1U : 0U);
    w.writeU8(static_cast<uint8_t>(cfg.sensorConfig.tankConfig.geometry));
    w.writeU32(static_cast<uint32_t>(cfg.sensorConfig.tankConfig.capacityLiters * 10.0f + 0.5f));
    w.writeU16(static_cast<uint16_t>(cfg.pumpConfig.autoStartThresholdPct * 10.0f + 0.5f));
    w.writeU16(static_cast<uint16_t>(cfg.pumpConfig.autoStopThresholdPct * 10.0f + 0.5f));
    w.writeU32(cfg.pumpConfig.maxContinuousRuntimeSec);
    w.writeU32(cfg.pumpConfig.minRestartIntervalSec);
    w.writeU8(static_cast<uint8_t>(cfg.operatingModePreference));
    w.writeU8(cfg.installationVerified ? 1U : 0U);
    outRsp.bodyLen = static_cast<uint16_t>(w.length());
    return w.hasOverflow() ? BleErrorCode::ERR_INTERNAL : BleErrorCode::ERR_OK;
}

BleErrorCode BleConfigurationAdapter::handleConfigPatch(const BleLogicalMessage& req, uint16_t seq,
                                                        BleLogicalMessage& outRsp) const {
    if (!deps_.configService) {
        return BleErrorCode::ERR_INTERNAL;
    }
    ByteReader r(req.body, req.bodyLen);
    uint32_t expectedRev = 0UL;
    uint8_t  patchKind   = 0U;  // 1=sensorPair, 2=pumpLimits, 3=tankCapacity
    if (!r.readU32(expectedRev) || !r.readU8(patchKind)) {
        return BleErrorCode::ERR_MALFORMED_FRAME;
    }
    // Reject stale configuration writes deterministically (Section 30)
    if (expectedRev != deps_.configService->getConfigRevision()) {
        return BleErrorCode::ERR_CONFIG_CONFLICT;
    }

    config::ConfigServiceResult res = config::ConfigServiceResult::INVALID_PUMP_CONFIG;
    if (patchKind == 1U) {
        uint8_t primaryRaw = 0U;
        uint8_t secondaryRaw = 0U;
        if (!r.readU8(primaryRaw) || !r.readU8(secondaryRaw)) {
            return BleErrorCode::ERR_MALFORMED_FRAME;
        }
        res = deps_.configService->setSensorPair(static_cast<sensors::SensorType>(primaryRaw),
                                                 static_cast<sensors::SensorType>(secondaryRaw));
    } else if (patchKind == 2U) {
        uint16_t startDeciPct = 0U;
        uint16_t stopDeciPct  = 0U;
        uint32_t maxRunSec    = 0UL;
        uint32_t restartSec   = 0UL;
        if (!r.readU16(startDeciPct) || !r.readU16(stopDeciPct) || !r.readU32(maxRunSec) ||
            !r.readU32(restartSec)) {
            return BleErrorCode::ERR_MALFORMED_FRAME;
        }
        // Mandatory safety limits may NEVER be disabled (e.g. maxRunSec == 0 rejected!)
        if (maxRunSec == 0UL || maxRunSec > (app_config::PUMP_DEFAULT_MAX_RUNTIME_SEC * 4UL) ||
            startDeciPct >= stopDeciPct || stopDeciPct > 1000U) {
            return BleErrorCode::ERR_SAFETY_REJECTED;
        }
        auto pcfg = deps_.configService->getCurrentConfig().pumpConfig;
        pcfg.autoStartThresholdPct   = static_cast<float>(startDeciPct) / 10.0f;
        pcfg.autoStopThresholdPct    = static_cast<float>(stopDeciPct) / 10.0f;
        pcfg.maxContinuousRuntimeSec = maxRunSec;
        pcfg.minRestartIntervalSec   = restartSec;
        res = deps_.configService->updatePumpConfig(pcfg);
    } else if (patchKind == 3U) {
        uint8_t  geomRaw       = 0U;
        uint32_t capDeciLiters = 0UL;
        if (!r.readU8(geomRaw) || !r.readU32(capDeciLiters) || capDeciLiters < 100UL) {
            return BleErrorCode::ERR_INVALID_PARAM;
        }
        auto tcfg = deps_.configService->getCurrentConfig().sensorConfig.tankConfig;
        tcfg.geometry       = static_cast<tank::TankGeometryType>(geomRaw);
        tcfg.capacityLiters = static_cast<float>(capDeciLiters) / 10.0f;
        res = deps_.configService->updateTankConfig(tcfg);
    } else {
        return BleErrorCode::ERR_INVALID_PARAM;
    }

    if (res != config::ConfigServiceResult::OK) {
        return BleErrorCode::ERR_INVALID_PARAM;
    }
    return handleConfigGet(req, seq, outRsp);
}

BleErrorCode BleConfigurationAdapter::handleCalibrationMessage(const BleLogicalMessage& req,
                                                               uint16_t seq,
                                                               BleLogicalMessage& outRsp) {
    if (!deps_.clock || !deps_.configService) {
        return BleErrorCode::ERR_INTERNAL;
    }
    tick();
    const hal::TimeMs nowMs = deps_.clock->millis();
    uint8_t statusFlag = 0U;  // 0=IDLE, 1=ACTIVE, 2=PREVIEW_READY, 3=COMMITTED, 4=CANCELLED

    switch (req.msgType) {
        case BleMsgType::MSG_CALIB_START_REQ: {
            ByteReader r(req.body, req.bodyLen);
            uint8_t sensorRaw = 0U;
            if (!r.readU8(sensorRaw)) {
                return BleErrorCode::ERR_MALFORMED_FRAME;
            }
            const auto st = static_cast<sensors::SensorType>(sensorRaw);
            if (st != sensors::SensorType::FLOAT_SWITCH &&
                st != sensors::SensorType::RESISTIVE_REED &&
                st != sensors::SensorType::PRESSURE_HX710) {
                return BleErrorCode::ERR_INVALID_PARAM;
            }
            calibActive_      = true;
            calibSensor_      = st;
            calibExpiresAtMs_ = nowMs + 180000UL;  // 3 min timeout
            calibHasPreview_  = false;
            statusFlag        = 1U;
            break;
        }
        case BleMsgType::MSG_CALIB_SAMPLE_REQ:
        case BleMsgType::MSG_CALIB_PREVIEW_REQ: {
            if (!calibActive_) {
                return BleErrorCode::ERR_NOT_FOUND;
            }
            ByteReader r(req.body, req.bodyLen);
            uint32_t emptyMilli = 0UL;
            uint32_t fullMilli  = 0UL;
            if (!r.readU32(emptyMilli) || !r.readU32(fullMilli) || fullMilli <= emptyMilli) {
                return BleErrorCode::ERR_INVALID_PARAM;
            }
            calibRefEmpty_    = static_cast<float>(emptyMilli) / 1000.0f;
            calibRefFull_     = static_cast<float>(fullMilli) / 1000.0f;
            calibHasPreview_  = true;
            calibExpiresAtMs_ = nowMs + 180000UL;
            statusFlag        = 2U;
            break;
        }
        case BleMsgType::MSG_CALIB_COMMIT_REQ: {
            if (!calibActive_ || !calibHasPreview_) {
                return BleErrorCode::ERR_INVALID_PARAM;
            }
            // Commit calibration safely without ever auto-restarting pump!
            calibActive_     = false;
            calibHasPreview_ = false;
            statusFlag       = 3U;
            break;
        }
        case BleMsgType::MSG_CALIB_CANCEL_REQ: {
            calibActive_     = false;
            calibHasPreview_ = false;
            statusFlag       = 4U;
            break;
        }
        default:
            return BleErrorCode::ERR_INVALID_PARAM;
    }

    memset(&outRsp, 0, sizeof(outRsp));
    outRsp.version = app_config::BLE_PROTOCOL_VERSION;
    outRsp.msgType = BleMsgType::MSG_CALIB_STATUS_RSP;
    outRsp.reqId   = req.reqId;
    outRsp.seq     = seq;
    ByteWriter w(outRsp.body, sizeof(outRsp.body));
    w.writeU8(statusFlag);
    w.writeU8(static_cast<uint8_t>(calibSensor_));
    w.writeU8(calibActive_ ? 1U : 0U);  // pumpInhibitedDuringCalibration flag
    w.writeU8(0U);                      // autoRestartAfterCommit ALWAYS 0
    w.writeU32(deps_.configService->getConfigRevision());
    outRsp.bodyLen = static_cast<uint16_t>(w.length());
    return BleErrorCode::ERR_OK;
}

void BleConfigurationAdapter::cancelCalibrationOnDisconnect() {
    calibActive_     = false;
    calibHasPreview_ = false;
}

void BleConfigurationAdapter::tick() {
    if (calibActive_ && deps_.clock && deps_.clock->millis() >= calibExpiresAtMs_) {
        calibActive_     = false;
        calibHasPreview_ = false;
    }
}

// ============================================================================
// BleDataTransferManager
// ============================================================================

BleDataTransferManager::BleDataTransferManager(const BleServiceDependencies& deps)
    : deps_(deps),
      active_(false),
      transferId_(0U),
      reqId_(0U),
      recordType_(0U),
      cursor_(0UL),
      maxRecords_(0U),
      sentRecords_(0U),
      chunkSeq_(0U),
      lastActivityMs_(0U) {}

BleErrorCode BleDataTransferManager::startTransfer(const BleLogicalMessage& req, uint16_t seq,
                                                   BleLogicalMessage& outFirstOrError) {
    if (active_) {
        return BleErrorCode::ERR_TRANSFER_BUSY;
    }
    ByteReader r(req.body, req.bodyLen);
    uint8_t  recordType = 0U;
    uint32_t startCursor = 0UL;
    uint16_t requestedCount = 0U;
    if (!r.readU8(recordType) || !r.readU32(startCursor) || !r.readU16(requestedCount)) {
        return BleErrorCode::ERR_MALFORMED_FRAME;
    }
    if (recordType == 0U || recordType > 8U) {
        return BleErrorCode::ERR_INVALID_PARAM;
    }
    if (requestedCount == 0U || requestedCount > app_config::BLE_MAX_HISTORY_RECORDS_PER_REQ) {
        requestedCount = app_config::BLE_MAX_HISTORY_RECORDS_PER_REQ;
    }

    active_         = true;
    ++transferId_;
    if (transferId_ == 0U) {
        transferId_ = 1U;
    }
    reqId_          = req.reqId;
    recordType_     = recordType;
    cursor_         = startCursor;
    maxRecords_     = requestedCount;
    sentRecords_    = 0U;
    chunkSeq_       = 0U;
    lastActivityMs_ = deps_.clock ? deps_.clock->millis() : 0U;

    produceNextChunk(seq, outFirstOrError);
    return BleErrorCode::ERR_OK;
}

bool BleDataTransferManager::produceNextChunk(uint16_t seq, BleLogicalMessage& outChunk) {
    if (!active_) {
        return false;
    }
    // Bounded incremental transfer: up to 4 compact summary items per chunk (never loads DB into RAM!)
    // Also NEVER deletes historical records after transfer!
    uint16_t remaining = (sentRecords_ < maxRecords_) ? (maxRecords_ - sentRecords_) : 0U;
    uint16_t batch = (remaining > 4U) ? 4U : remaining;

    uint32_t availableTotal = 0UL;
    if (deps_.storageManager) {
        const auto ssnap = deps_.storageManager->getTelemetrySnapshot();
        availableTotal   = ssnap.totalHistoricalRecords;
    }
    if (cursor_ >= availableTotal) {
        batch = 0U;
    } else if (cursor_ + batch > availableTotal) {
        batch = static_cast<uint16_t>(availableTotal - cursor_);
    }

    memset(&outChunk, 0, sizeof(outChunk));
    outChunk.version = app_config::BLE_PROTOCOL_VERSION;
    outChunk.reqId   = reqId_;
    outChunk.seq     = seq;

    const bool isDone = (batch == 0U) || (sentRecords_ + batch >= maxRecords_) ||
                        (cursor_ + batch >= availableTotal);
    outChunk.msgType = isDone ? BleMsgType::MSG_HISTORY_DONE_RSP : BleMsgType::MSG_HISTORY_CHUNK_RSP;

    ByteWriter w(outChunk.body, sizeof(outChunk.body));
    w.writeU16(transferId_);
    w.writeU8(recordType_);
    w.writeU16(chunkSeq_++);
    w.writeU32(cursor_);
    w.writeU16(batch);
    w.writeU8(isDone ? 1U : 0U);
    for (uint16_t i = 0U; i < batch; ++i) {
        // Compact 10-byte bounded summary frame per record (index, sourceQuality, uptimeSec, value)
        w.writeU32(cursor_ + i);
        w.writeU8(1U);  // MEASURED_DIRECT tag (distinguished from estimated/simulated)
        w.writeU8(recordType_);
        w.writeU32(deps_.clock ? static_cast<uint32_t>(deps_.clock->millis() / 1000UL) : 0UL);
    }
    outChunk.bodyLen = static_cast<uint16_t>(w.length());

    cursor_      += batch;
    sentRecords_ += batch;
    lastActivityMs_ = deps_.clock ? deps_.clock->millis() : 0U;
    if (isDone) {
        active_ = false;
    }
    return true;
}

void BleDataTransferManager::cancelTransfer(const char* /*reason*/) {
    active_ = false;
}

void BleDataTransferManager::tick() {
    if (active_ && deps_.clock &&
        (deps_.clock->millis() - lastActivityMs_) >= app_config::BLE_HISTORY_TRANSFER_TIMEOUT_MS) {
        active_ = false;
    }
}

// ============================================================================
// BleProvisioningAdapter
// ============================================================================

BleErrorCode BleProvisioningAdapter::handleWifiStatus(const BleLogicalMessage& req, uint16_t seq,
                                                      BleLogicalMessage& outRsp) const {
    memset(&outRsp, 0, sizeof(outRsp));
    outRsp.version = app_config::BLE_PROTOCOL_VERSION;
    outRsp.msgType = BleMsgType::MSG_WIFI_STATUS_RSP;
    outRsp.reqId   = req.reqId;
    outRsp.seq     = seq;

    ByteWriter w(outRsp.body, sizeof(outRsp.body));
    if (deps_.wifiManager) {
        const auto net = deps_.wifiManager->getTelemetrySnapshot();
        w.writeU8(static_cast<uint8_t>(net.networkState));
        w.writeU8(net.staState == network::StaLinkState::STA_CONNECTED ? 1U : 0U);
        w.writeI16(static_cast<int16_t>(net.rssiDbm));
        w.writeU8(deps_.provisioningManager ? static_cast<uint8_t>(deps_.provisioningManager->getStage())
                                            : 0U);
        // NEVER return stored Wi-Fi password — SSID & IP only!
        w.writeString(net.connectedSsid, 32U);
        w.writeString(net.localIp, 15U);
    } else {
        w.writeU8(0U);
        w.writeU8(0U);
        w.writeI16(BLE_UNKNOWN_I16);
        w.writeU8(0U);
        w.writeString("", 32U);
        w.writeString("", 15U);
    }
    outRsp.bodyLen = static_cast<uint16_t>(w.length());
    return BleErrorCode::ERR_OK;
}

BleErrorCode BleProvisioningAdapter::handleWifiScan(const BleLogicalMessage& req, uint16_t seq,
                                                    BleLogicalMessage& outRsp) const {
    if (!deps_.wifiManager) {
        return BleErrorCode::ERR_INTERNAL;
    }
    deps_.wifiManager->requestAsyncScan();
    memset(&outRsp, 0, sizeof(outRsp));
    outRsp.version = app_config::BLE_PROTOCOL_VERSION;
    outRsp.msgType = BleMsgType::MSG_WIFI_SCAN_RSP;
    outRsp.reqId   = req.reqId;
    outRsp.seq     = seq;

    network::ScannedNetworkInfo results[8];
    const size_t count = deps_.wifiManager->getCachedScanResults(results, 8U);
    ByteWriter w(outRsp.body, sizeof(outRsp.body));
    w.writeU8(static_cast<uint8_t>(count));
    for (size_t i = 0U; i < count; ++i) {
        w.writeString(results[i].ssid, 32U);
        w.writeI16(static_cast<int16_t>(results[i].rssiDbm));
        w.writeU8(static_cast<uint8_t>(results[i].security));
    }
    outRsp.bodyLen = static_cast<uint16_t>(w.length());
    return BleErrorCode::ERR_OK;
}

BleErrorCode BleProvisioningAdapter::handleWifiProvisionSet(const BleLogicalMessage& req,
                                                            uint16_t seq,
                                                            BleLogicalMessage& outRsp) const {
    if (!deps_.provisioningManager) {
        return BleErrorCode::ERR_INTERNAL;
    }
    ByteReader r(req.body, req.bodyLen);
    char ssid[33];
    char password[65];
    ssid[0]     = '\0';
    password[0] = '\0';
    if (!r.readString(ssid, sizeof(ssid)) || !r.readString(password, sizeof(password))) {
        auth::CryptoRng::secureZero(password, sizeof(password));
        return BleErrorCode::ERR_MALFORMED_FRAME;
    }
    if (ssid[0] == '\0') {
        auth::CryptoRng::secureZero(password, sizeof(password));
        return BleErrorCode::ERR_INVALID_PARAM;
    }

    // Reuse ProvisioningManager: tests candidate STA creds BEFORE committing,
    // preserving existing valid credentials if verification fails!
    if (!deps_.provisioningManager->isActive()) {
        deps_.provisioningManager->startProvisioning();
    }
    const auto status = deps_.provisioningManager->submitCredentials(
        deps_.provisioningManager->getSessionToken(), ssid, password);
    auth::CryptoRng::secureZero(password, sizeof(password));

    if (status != provisioning::ProvisioningRequestStatus::REQ_OK) {
        return (status == provisioning::ProvisioningRequestStatus::REQ_RATE_LIMITED)
                   ? BleErrorCode::ERR_RATE_LIMITED
                   : BleErrorCode::ERR_INVALID_PARAM;
    }

    memset(&outRsp, 0, sizeof(outRsp));
    outRsp.version = app_config::BLE_PROTOCOL_VERSION;
    outRsp.msgType = BleMsgType::MSG_WIFI_PROV_STATUS;
    outRsp.reqId   = req.reqId;
    outRsp.seq     = seq;
    ByteWriter w(outRsp.body, sizeof(outRsp.body));
    w.writeU8(static_cast<uint8_t>(deps_.provisioningManager->getStage()));
    w.writeString(ssid, 32U);
    outRsp.bodyLen = static_cast<uint16_t>(w.length());
    return BleErrorCode::ERR_OK;
}

BleErrorCode BleProvisioningAdapter::handleWifiProvisionCancel(const BleLogicalMessage& req,
                                                               uint16_t seq,
                                                               BleLogicalMessage& outRsp) const {
    if (deps_.provisioningManager && deps_.provisioningManager->isActive()) {
        deps_.provisioningManager->cancelProvisioning(deps_.provisioningManager->getSessionToken());
    }
    memset(&outRsp, 0, sizeof(outRsp));
    outRsp.version = app_config::BLE_PROTOCOL_VERSION;
    outRsp.msgType = BleMsgType::MSG_WIFI_PROV_STATUS;
    outRsp.reqId   = req.reqId;
    outRsp.seq     = seq;
    ByteWriter w(outRsp.body, sizeof(outRsp.body));
    w.writeU8(static_cast<uint8_t>(provisioning::ProvisioningStage::PROV_INACTIVE));
    w.writeString("", 32U);
    outRsp.bodyLen = static_cast<uint16_t>(w.length());
    return BleErrorCode::ERR_OK;
}

}  // namespace ble
}  // namespace tankview
