#include "ApiRouter.h"
#include "feature_config.h"

#if !ENABLE_WEB_READONLY_MONITOR
#include <stdio.h>
#include <string.h>

#if ENABLE_BLE
#include "BleManager.h"
#endif

#include "ApiResponse.h"
#include "ApplicationCoordinator.h"
#include "CommandGateway.h"
#include "CryptoRng.h"
#include "HistoricalPayloads.h"
#include "NetworkConfigStore.h"
#include "PredictionEngine.h"
#include "ResourceManager.h"
#include "SafetyManager.h"
#include "SensorManager.h"
#include "StorageManager.h"
#include "TaskManager.h"
#include "TimeService.h"
#include "WiFiManager.h"
#include "feature_config.h"

namespace tankview {
namespace api {

namespace {

const char* dataQualityToApiStr(storage::DataQuality q) {
    switch (q) {
        case storage::DataQuality::VALID:
            return "VALID";
        case storage::DataQuality::DEGRADED:
            return "DEGRADED";
        case storage::DataQuality::INCOMPLETE:
            return "INCOMPLETE";
        case storage::DataQuality::SIMULATED:
            return "SIMULATED";
        case storage::DataQuality::INVALID:
        default:
            return "INVALID";
    }
}

const char* modelStateToApiStr(prediction::ModelState s) {
    switch (s) {
        case prediction::ModelState::UNTRAINED:
            return "UNTRAINED";
        case prediction::ModelState::LEARNING:
            return "LEARNING";
        case prediction::ModelState::READY:
            return "READY";
        case prediction::ModelState::DEGRADED:
            return "DEGRADED";
        case prediction::ModelState::STALE:
            return "STALE";
        case prediction::ModelState::INVALIDATED:
            return "INVALIDATED";
        default:
            return "UNKNOWN";
    }
}

const char* confidenceToApiStr(prediction::ConfidenceLevel c) {
    switch (c) {
        case prediction::ConfidenceLevel::CONF_HIGH:
            return "HIGH";
        case prediction::ConfidenceLevel::CONF_MODERATE:
            return "MODERATE";
        case prediction::ConfidenceLevel::CONF_LOW:
            return "LOW";
        case prediction::ConfidenceLevel::CONF_VERY_LOW:
            return "VERY_LOW";
        case prediction::ConfidenceLevel::CONF_UNAVAILABLE:
        default:
            return "UNAVAILABLE";
    }
}

}  // namespace

// ============================================================================
// Section 18: Cursor-Paginated Historical Data Endpoints
// ============================================================================

void ApiRouter::handleGetHistory(const ApiRequest& req, ApiResponse& resp,
                                 storage::HistoricalRecordType type) {
    const char* reqId = req.identity.requestId;
    if (deps_.storageManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "STORAGE_UNAVAILABLE",
                                      "StorageManager unavailable", reqId);
        return;
    }

    uint32_t limit  = static_cast<uint32_t>(app_config::HISTORY_DEFAULT_PAGE_LIMIT);
    uint32_t cursor = 0UL;
    if (ApiResponseHelper::getQueryUInt(req.query, "limit", limit)) {
        if (limit == 0UL || limit > app_config::HISTORY_MAX_PAGE_LIMIT) {
            ApiResponseHelper::writeError(resp, 422U, "INVALID_PAGE_LIMIT",
                                          "limit must be within 1..20", reqId);
            return;
        }
    }
    // Phase 14 Resource Pressure Admission Control: cap page size cleanly under memory pressure
    if (deps_.resourceManager != nullptr) {
        limit = static_cast<uint32_t>(
            deps_.resourceManager->getEffectiveHistoryPageLimit(static_cast<uint8_t>(limit)));
    }
    ApiResponseHelper::getQueryUInt(req.query, "cursor", cursor);

    uint32_t filterCfgRev = 0UL;
    const bool hasCfgRev  = ApiResponseHelper::getQueryUInt(req.query, "configurationRevision",
                                                            filterCfgRev);
    uint32_t filterCalRev = 0UL;
    const bool hasCalRev  = ApiResponseHelper::getQueryUInt(req.query, "calibrationRevision",
                                                            filterCalRev);
    char filterQuality[16] = {0};
    const bool hasQuality  = ApiResponseHelper::getQueryString(req.query, "dataQuality",
                                                               filterQuality, sizeof(filterQuality));

    const storage::HistoricalLogFile* logFile = nullptr;
    switch (type) {
        case storage::HistoricalRecordType::PUMP_SESSION:
            logFile = &deps_.storageManager->getSessionLog();
            break;
        case storage::HistoricalRecordType::WATER_LEVEL:
            logFile = &deps_.storageManager->getWaterLevelLog();
            break;
        case storage::HistoricalRecordType::FLOAT_TRANSITION:
            logFile = &deps_.storageManager->getFloatTransitionLog();
            break;
        case storage::HistoricalRecordType::CONSUMPTION_OBSERVATION:
            logFile = &deps_.storageManager->getConsumptionLog();
            break;
        case storage::HistoricalRecordType::FAULT_RECORD:
            logFile = &deps_.storageManager->getFaultLog();
            break;
        default:
            break;
    }
    if (logFile == nullptr) {
        ApiResponseHelper::writeError(resp, 404U, "HISTORY_LOG_NOT_FOUND", "Unknown log", reqId);
        return;
    }

    const uint32_t totalRecords = logFile->getValidRecordCount();
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("recordType", storage::historicalRecordTypeToStr(type));
    w.keyUInt("totalRecords", totalRecords);
    w.keyUInt("limit", limit);
    w.keyUInt("cursor", cursor);
    w.key("items");
    w.beginArray();

    // Stream in bounded chunks (<= 5 records at a time) — NEVER load full history into RAM!
    uint32_t scannedOffset = cursor;
    uint32_t emitted       = 0UL;
    bool hasMore           = false;

    while (emitted < limit && scannedOffset < totalRecords) {
        const size_t need = (limit - emitted < 5UL) ? static_cast<size_t>(limit - emitted) : 5U;
        size_t readCount  = 0U;
        if (logFile->readPageFromNewest(scannedOffset, need, histChunk_, readCount) !=
                storage::StorageResult::SUCCESS ||
            readCount == 0U) {
            break;
        }
        for (size_t i = 0U; i < readCount && emitted < limit; ++i) {
            ++scannedOffset;
            const storage::HistoricalRecordEnvelope& env = histChunk_[i];
            if (hasCfgRev && env.configRevision != filterCfgRev) {
                continue;
            }
            if (hasCalRev && env.calibrationRevision != filterCalRev) {
                continue;
            }
            if (hasQuality && strcmp(dataQualityToApiStr(env.dataQuality), filterQuality) != 0) {
                continue;
            }
            w.beginObject();
            w.keyUInt("recordId", env.recordId);
            w.keyUInt("sequence", env.sequenceNumber);
            w.keyUInt("bootId", env.bootId);
            w.keyUInt("monotonicMs", env.monotonicMs);
            if (env.timeValidity == timesvc::TimeValidity::VALID_SYNCED &&
                env.wallClockEpochSec > 0ULL) {
                w.keyUInt64("timestamp", env.wallClockEpochSec);
            } else {
                w.keyNull("timestamp");  // Honest null when wall clock unavailable!
            }
            w.keyString("timeValidity", ApiResponseHelper::timeValidityToApiStr(env.timeValidity));
            w.keyUInt("configurationRevision", env.configRevision);
            w.keyUInt("calibrationRevision", env.calibrationRevision);
            w.keyString("dataQuality", dataQualityToApiStr(env.dataQuality));

            if (type == storage::HistoricalRecordType::PUMP_SESSION) {
                storage::PersistedPumpSession ps{};
                if (storage::PersistedPumpSession::decode(env.payload, env.payloadLength, ps) ==
                    storage::StorageResult::SUCCESS) {
                    w.keyUInt("sessionId", ps.sessionId);
                    w.keyUInt("durationSec", ps.monotonicDurationSec);
                    w.keyBool("durationKnown", ps.durationKnown);
                    w.keyBool("normalCompletion", ps.normalCompletion);
                    w.keyBool("interrupted", ps.interrupted);
                    w.keyBool("physicalOperationVerified", ps.physicalOperationVerified);
                    w.keyBool("timingLearningEligible", ps.timingLearningEligible);
                    w.keyBool("volumetricLearningEligible", ps.volumetricLearningEligible);
                    w.keyUInt("safetyEventCount", static_cast<uint32_t>(ps.safetyEventCount));
                    w.keyString("operatingMode",
                                ApiResponseHelper::pumpModeToApiStr(ps.operatingMode));
                    w.keyString("primarySensor",
                                ApiResponseHelper::sensorTypeToApiStr(ps.configuredPrimarySensor));
                    w.keyString("activeMeasurementSource",
                                ApiResponseHelper::sensorTypeToApiStr(ps.activeMeasurementSource));
                    w.keyOptionalFloat("startLevelPct", ps.startLevelPct.hasValue(),
                                       ps.startLevelPct.valueOr(0.0f), 1U);
                    w.keyOptionalFloat("endLevelPct", ps.endLevelPct.hasValue(),
                                       ps.endLevelPct.valueOr(0.0f), 1U);
                    w.keyOptionalFloat("estimatedVolumeDeltaLiters",
                                       ps.estimatedVolumeDeltaLiters.hasValue(),
                                       ps.estimatedVolumeDeltaLiters.valueOr(0.0f), 1U);
                }
            } else if (type == storage::HistoricalRecordType::WATER_LEVEL) {
                storage::PersistedWaterLevelRecord wl{};
                if (storage::PersistedWaterLevelRecord::decode(env.payload, env.payloadLength,
                                                               wl) ==
                    storage::StorageResult::SUCCESS) {
                    w.keyString("sensorType", ApiResponseHelper::sensorTypeToApiStr(wl.sensorType));
                    w.keyOptionalFloat("waterDepthMeters", wl.waterDepthMeters.hasValue(),
                                       wl.waterDepthMeters.valueOr(0.0f), 3U);
                    w.keyOptionalFloat("waterLevelPct", wl.waterLevelPct.hasValue(),
                                       wl.waterLevelPct.valueOr(0.0f), 2U);
                    w.keyOptionalFloat("waterVolumeLiters", wl.waterVolumeLiters.hasValue(),
                                       wl.waterVolumeLiters.valueOr(0.0f), 1U);
                    w.keyOptionalFloat("minBoundPct", wl.minBoundPct.hasValue(),
                                       wl.minBoundPct.valueOr(0.0f), 1U);
                    w.keyOptionalFloat("maxBoundPct", wl.maxBoundPct.hasValue(),
                                       wl.maxBoundPct.valueOr(0.0f), 1U);
                    w.keyBool("commandedPumpOn", wl.commandedPumpOn);
                    w.keyBool("measurementValid", wl.measurementValid);
                }
            } else if (type == storage::HistoricalRecordType::FLOAT_TRANSITION) {
                storage::PersistedFloatTransitionRecord ft{};
                if (storage::PersistedFloatTransitionRecord::decode(env.payload, env.payloadLength,
                                                                    ft) ==
                    storage::StorageResult::SUCCESS) {
                    w.keyBool("previousState", ft.previousState);
                    w.keyBool("newState", ft.newState);
                    w.keyBool("commandedPumpOn", ft.commandedPumpOn);
                    w.keyBool("measurementValid", ft.measurementValid);
                    if (ft.timeSincePrevKnown) {
                        w.keyUInt("timeSincePrevSec", ft.timeSincePrevSec);
                    } else {
                        w.keyNull("timeSincePrevSec");
                    }
                }
            } else if (type == storage::HistoricalRecordType::CONSUMPTION_OBSERVATION) {
                storage::PersistedConsumptionObservation co{};
                if (storage::PersistedConsumptionObservation::decode(env.payload, env.payloadLength,
                                                                     co) ==
                    storage::StorageResult::SUCCESS) {
                    w.keyString("sensorType", ApiResponseHelper::sensorTypeToApiStr(co.sensorType));
                    w.keyUInt("observationDurationSec", co.observationDurationSec);
                    w.keyBool("floatIntervalOnly", co.floatIntervalOnly);
                    w.keyOptionalFloat("startLevelPct", co.startLevelPct.hasValue(),
                                       co.startLevelPct.valueOr(0.0f), 1U);
                    w.keyOptionalFloat("endLevelPct", co.endLevelPct.hasValue(),
                                       co.endLevelPct.valueOr(0.0f), 1U);
                    w.keyOptionalFloat("observedNetVolumeReductionLiters",
                                       co.observedNetVolumeReductionLiters.hasValue(),
                                       co.observedNetVolumeReductionLiters.valueOr(0.0f), 1U);
                    w.keyOptionalFloat("uncertaintyPct", co.uncertaintyPct.hasValue(),
                                       co.uncertaintyPct.valueOr(0.0f), 1U);
                }
            } else if (type == storage::HistoricalRecordType::FAULT_RECORD) {
                storage::PersistedFaultRecord fr{};
                if (storage::PersistedFaultRecord::decode(env.payload, env.payloadLength, fr) ==
                    storage::StorageResult::SUCCESS) {
                    w.keyUInt("faultId", fr.faultId);
                    w.keyString("code", fault::getFaultMetadata(fr.code).shortName);
                    w.keyString("category", fault::faultCategoryToStr(fr.category));
                    w.keyString("severity", fault::faultSeverityToStr(fr.severity));
                    w.keyString("confidence", fault::faultConfidenceToStr(fr.confidence));
                    w.keyUInt("occurrenceCount", fr.occurrenceCount);
                    w.keyBool("acknowledged", fr.acknowledged);
                    w.keyBool("recoveryEligible", fr.recoveryEligible);
                    w.keyUInt("relatedSessionId", fr.relatedSessionId);
                }
            }
            w.endObject();
            ++emitted;
        }
        if (readCount < need) {
            break;
        }
    }
    hasMore = (scannedOffset < totalRecords);

    w.endArray();
    w.keyUInt("returned", emitted);
    w.keyBool("hasMore", hasMore);
    if (hasMore) {
        w.keyUInt("nextCursor", scannedOffset);
    } else {
        w.keyNull("nextCursor");
    }
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
}

// ============================================================================
// Section 19: Statistics Endpoints
// ============================================================================

void ApiRouter::handleGetStatistics(const ApiRequest& req, ApiResponse& resp,
                                    const char* category) {
    const char* reqId = req.identity.requestId;
    if (deps_.storageManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "STORAGE_UNAVAILABLE",
                                      "StorageManager unavailable", reqId);
        return;
    }

    char windowStr[20] = {0};
    const bool hasWindow =
        ApiResponseHelper::getQueryString(req.query, "window", windowStr, sizeof(windowStr));
    const bool synced = (deps_.timeService != nullptr && deps_.timeService->hasValidWallClock());
    if (hasWindow && (strcmp(windowStr, "daily") == 0 || strcmp(windowStr, "weekly") == 0 ||
                      strcmp(windowStr, "monthly") == 0)) {
        if (!synced) {
            ApiResponseHelper::writeError(
                resp, 422U, "WALL_CLOCK_UNSYNCHRONIZED",
                "Calendar aggregation requires synchronized wall-clock time", reqId,
                "time_unsynchronized");
            return;
        }
    }

    const hal::TimeMs uptime = deps_.clock != nullptr ? deps_.clock->millis() : 0UL;
    const uint32_t totalRec  = deps_.storageManager->getTelemetrySnapshot().totalHistoricalRecords;
    const stats::OperationalStatsSnapshot snap =
        deps_.storageManager->getStatistics().getSnapshot(uptime, totalRec);

    const bool isFloatOnly =
        (deps_.sensorManager != nullptr &&
         deps_.sensorManager->getConfig().primaryType == sensors::SensorType::FLOAT_SWITCH);

    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("category", category);
    w.keyString("window", hasWindow ? windowStr : "lifetime");
    w.keyBool("calendarAggregationAvailable", synced);

    if (strcmp(category, "all") == 0 || strcmp(category, "pump") == 0) {
        w.keyUInt("totalPumpingSessions",
                  snap.totalCompletedSessions + snap.totalInterruptedSessions);
        w.keyUInt("completedSessions", snap.totalCompletedSessions);
        w.keyUInt("interruptedSessions", snap.totalInterruptedSessions);
        w.keyUInt64("totalCommandedRuntimeSec", snap.totalCommandedPumpRuntimeSec);
        w.keyUInt("averageFillingDurationSec", snap.averageCompletedSessionSec);
    }
    if (strcmp(category, "all") == 0 || strcmp(category, "water") == 0) {
        // Never invent volumetric statistics for uncalibrated/float-only installations!
        if (isFloatOnly) {
            w.keyNull("observedNetDepletionLiters");
            w.keyBool("volumetricStatsAvailable", false);
        } else {
            w.keyBool("volumetricStatsAvailable",
                      deps_.sensorManager != nullptr &&
                          deps_.sensorManager->getTankModel().isConfigured());
            w.keyNull("observedNetDepletionLiters");
        }
    }
    if (strcmp(category, "all") == 0 || strcmp(category, "faults") == 0) {
        w.keyUInt("criticalFaultCount", snap.criticalFaultCount);
        w.keyUInt("sensorFailureCount", snap.sensorFailureCount);
        w.keyUInt("runtimeViolationCount", snap.runtimeViolationCount);
        w.keyUInt("unexpectedResetCount", snap.unexpectedResetCount);
    }
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
}

// ============================================================================
// Section 20: Predictive Intelligence Endpoints
// ============================================================================

void ApiRouter::handleGetPredictions(const ApiRequest& req, ApiResponse& resp,
                                     const char* subPath) {
    const char* reqId = req.identity.requestId;
    if (deps_.predictionEngine == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "PREDICTION_UNAVAILABLE",
                                      "PredictionEngine unavailable", reqId);
        return;
    }
    const prediction::PredictionTelemetrySnapshot& pt = deps_.predictionEngine->getTelemetry();
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("view", subPath);
    w.keyString("overallState", modelStateToApiStr(pt.overallState));
    w.keyUInt("learningSampleCount", pt.completedLearningSamples);
    w.keyUInt("minRequiredSamples", pt.minRequiredSamples);
    w.keyUInt("modelRevision", pt.modelRevision);
    w.keyBool("predictiveOperationAvailable", pt.predictiveOperationAvailable);
    w.keyBool("physicalPredictivePumpingEnabled", false);

    if (strcmp(subPath, "models") == 0) {
        w.keyString("durationModelState", modelStateToApiStr(pt.durationModelState));
        w.keyString("rateModelState", modelStateToApiStr(pt.rateModelState));
        w.keyString("floatModelState", modelStateToApiStr(pt.floatModelState));
        w.keyString("consumptionModelState", modelStateToApiStr(pt.consumptionModelState));
        w.keyUInt("modelAgeSec", pt.modelAgeSec);
    } else if (strcmp(subPath, "diagnostics") == 0) {
        w.keyUInt("lastComputeDurationUs", pt.lastComputeDurationUs);
        w.keyUInt("lastTrainingDurationUs", pt.lastTrainingDurationUs);
        w.keyBool("modelDriftDetected", pt.anomalies.modelDriftDetected);
        w.keyBool("increasingFillingDuration", pt.anomalies.increasingFillingDuration);
        w.keyBool("decliningNetFillRate", pt.anomalies.decliningNetFillRate);
        w.keyOptionalFloat("durationMaeSec", pt.errorSummary.durationEvaluatedCount > 0U,
                           pt.errorSummary.durationMaeSec, 2U);
        w.keyOptionalFloat("durationNormalizedMaePct", pt.errorSummary.durationEvaluatedCount > 0U,
                           pt.errorSummary.durationNormalizedMaePct, 2U);
    } else {
        w.keyOptionalFloat("expectedFillingDurationSec", pt.expectedFillDurationAvailable,
                           pt.expectedFillDurationSec, 1U);
        w.keyOptionalFloat("estimatedNetFillRateLpm", pt.netFillRateAvailable, pt.netFillRateLpm,
                           2U);
        w.keyOptionalFloat("estimatedNetDepletionLph", pt.netDepletionRateAvailable,
                           pt.netDepletionLph, 2U);
        w.keyOptionalFloat("estimatedWaterLevelPct", pt.estimatedLevelAvailable,
                           pt.estimatedLevelPct, 2U);
        w.keyOptionalFloat("estimatedLevelLowerPct", pt.estimatedLevelAvailable,
                           pt.estimatedLevelLowerPct, 2U);
        w.keyOptionalFloat("estimatedLevelUpperPct", pt.estimatedLevelAvailable,
                           pt.estimatedLevelUpperPct, 2U);
        w.keyOptionalFloat("estimatedTimeToFullSec", pt.timeToFullAvailable, pt.timeToFullSec, 1U);
        w.keyOptionalFloat("estimatedTimeToRefillSec", pt.timeToRefillAvailable, pt.timeToRefillSec,
                           1U);
        w.keyString("confidenceLevel", confidenceToApiStr(pt.confidenceLevel));
        w.keyFloat("confidenceScorePct", pt.confidenceScorePct, 1U);
        w.keyUInt("estimateAgeSec", pt.estimateAgeSec);
    }
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
}

void ApiRouter::handlePostPredictionsReset(const ApiRequest& req, ApiResponse& resp,
                                           const security::AuthContext& auth) {
    const char* reqId = req.identity.requestId;
    if (!validateJsonBody(req, resp, reqId)) {
        return;
    }
    bool confirmed = false;
    if (JsonParser::getBool(req.body, req.bodyLen, "confirmed", confirmed) !=
            JsonParser::ParseStatus::JSON_OK ||
        !confirmed) {
        ApiResponseHelper::writeError(resp, 422U, "CONFIRMATION_REQUIRED",
                                      "confirmed=true required to reset learned models", reqId);
        return;
    }
    if (deps_.commandGateway == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "COMMAND_GATEWAY_UNAVAILABLE",
                                      "CommandGateway unavailable", reqId);
        return;
    }
    commands::GatewayCommand cmd{};
    cmd.type      = commands::GatewayCommandType::GCMD_PREDICTION_RESET;
    cmd.source    = commands::GatewayCommandSource::GSRC_REST_API;
    cmd.confirmed = true;
    cmd.auth      = auth;
    const commands::CommandSubmitOutcome out = deps_.commandGateway->submit(cmd);
    if (!out.accepted) {
        ApiResponseHelper::writeError(resp, out.httpStatus, out.errorCode, out.message, reqId);
        return;
    }
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("commandId", out.commandId);
    w.keyString("status", commands::gatewayCommandStateToStr(out.state));
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 202U, reqId, getCurrentConfigRevision());
}

// ============================================================================
// Section 21: Network Endpoints (ZERO credentials ever exposed!)
// ============================================================================

void ApiRouter::handleGetNetworkStatus(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    if (deps_.wifiManager != nullptr) {
        const network::NetworkTelemetrySnapshot nt = deps_.wifiManager->getTelemetrySnapshot();
        w.keyString("operatingMode", network::wifiModeToStr(nt.configuredMode));
        w.keyString("networkState", network::networkStateToStr(nt.networkState));
        w.keyString("apState", network::apStateToStr(nt.apState));
        w.keyString("apPolicy", network::apPolicyToStr(nt.apPolicy));
        w.keyString("availability", network::availabilityToStr(nt.availability));
        w.keyString("connectedSsid", nt.connectedSsid);
        w.keyString("apSsid", nt.apSsid);
        w.keyString("staIp", nt.localIp);
        w.keyString("apIp", nt.apIp);
        w.keyUInt("apClientCount", nt.apClientCount);
        w.keyString("hostname", nt.hostname);
        w.keyInt("rssiDbm", nt.rssiDbm);
        w.keyUInt("connectionDurationSec", nt.connectionDurationSec);
        w.keyUInt("reconnectionCount", nt.reconnectCount);
        w.keyBool("mdnsActive", nt.mdnsActive);
        w.keyBool("bleSupported", ENABLE_BLE != 0);
        char apUrl[32];
        snprintf(apUrl, sizeof(apUrl), "https://%s", nt.apIp[0] != '\0' ? nt.apIp : "192.168.4.1");
        w.keyString("directApUrl", apUrl);
        w.key("supportedModes");
        w.beginArray();
        w.valueString("DISABLED");
        w.valueString("AP");
        w.valueString("STA");
        w.valueString("AP+STA");
#if ENABLE_BLE
        w.valueString("BLE");
#endif
        w.endArray();
        w.keyString("timeValidity", ApiResponseHelper::timeValidityToApiStr(nt.timeValidity));
    }
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetNetworkConfig(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    if (deps_.wifiManager != nullptr) {
        const network::NetworkConfiguration& nc = deps_.wifiManager->getConfig();
        const network::NetworkTelemetrySnapshot nt = deps_.wifiManager->getTelemetrySnapshot();
        w.keyString("operatingMode", network::wifiModeToStr(nc.operatingMode));
        w.keyString("apPolicy", network::apPolicyToStr(nc.apPolicy));
        w.keyString("apSsid", nt.apSsid);
        w.keyString("apIp", nt.apIp);
        w.keyString("apState", network::apStateToStr(nt.apState));
        w.keyUInt("apClientCount", nt.apClientCount);
        w.keyBool("hasStaCredentials", nc.hasStaCredentials);
        w.keyString("configuredSsid", nc.hasStaCredentials ? nc.staSsid : "");
        // NEVER emit staPassword or AP secret!
        w.keyString("hostname", nc.hostname);
        w.keyBool("autoReconnectEnabled", nc.autoReconnectEnabled);
        w.keyBool("mdnsActive", nt.mdnsActive);
        w.keyBool("ntpEnabled", nc.ntpEnabled);
        w.keyInt("timezoneOffsetMinutes", nc.timezoneOffsetMinutes);
        w.keyBool("bleSupported", ENABLE_BLE != 0);
        w.key("supportedModes");
        w.beginArray();
        w.valueString("DISABLED");
        w.valueString("AP");
        w.valueString("STA");
        w.valueString("AP+STA");
#if ENABLE_BLE
        w.valueString("BLE");
#endif
        w.endArray();
    }
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetNetworkScan(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.key("networks");
    w.beginArray();
    if (deps_.wifiManager != nullptr) {
        network::ScannedNetworkInfo list[app_config::WIFI_MAX_SCAN_RESULTS];
        const size_t count =
            deps_.wifiManager->getCachedScanResults(list, app_config::WIFI_MAX_SCAN_RESULTS);
        for (size_t i = 0U; i < count; ++i) {
            w.beginObject();
            w.keyString("ssid", list[i].ssid);
            w.keyInt("rssiDbm", list[i].rssiDbm);
            w.keyUInt("channel", list[i].channel);
            w.endObject();
        }
    }
    w.endArray();
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handlePostNetworkScan(const ApiRequest& req, ApiResponse& resp,
                                      const security::AuthContext& auth) {
    const char* reqId = req.identity.requestId;
    if (deps_.commandGateway == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "COMMAND_GATEWAY_UNAVAILABLE",
                                      "CommandGateway unavailable", reqId);
        return;
    }
    commands::GatewayCommand cmd{};
    cmd.type   = commands::GatewayCommandType::GCMD_NETWORK_SCAN;
    cmd.source = commands::GatewayCommandSource::GSRC_REST_API;
    cmd.auth   = auth;
    const commands::CommandSubmitOutcome out = deps_.commandGateway->submit(cmd);
    if (!out.accepted) {
        ApiResponseHelper::writeError(resp, out.httpStatus, out.errorCode, out.message, reqId);
        return;
    }
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("commandId", out.commandId);
    w.keyString("status", commands::gatewayCommandStateToStr(out.state));
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 202U, reqId, getCurrentConfigRevision());
}

void ApiRouter::handlePostNetworkReconnect(const ApiRequest& req, ApiResponse& resp,
                                           const security::AuthContext& auth) {
    const char* reqId = req.identity.requestId;
    if (deps_.commandGateway == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "COMMAND_GATEWAY_UNAVAILABLE",
                                      "CommandGateway unavailable", reqId);
        return;
    }
    commands::GatewayCommand cmd{};
    cmd.type   = commands::GatewayCommandType::GCMD_NETWORK_RECONNECT;
    cmd.source = commands::GatewayCommandSource::GSRC_REST_API;
    cmd.auth   = auth;
    const commands::CommandSubmitOutcome out = deps_.commandGateway->submit(cmd);
    if (!out.accepted) {
        ApiResponseHelper::writeError(resp, out.httpStatus, out.errorCode, out.message, reqId);
        return;
    }
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("commandId", out.commandId);
    w.keyString("status", commands::gatewayCommandStateToStr(out.state));
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 202U, reqId, getCurrentConfigRevision());
}

void ApiRouter::handlePutNetworkMode(const ApiRequest& req, ApiResponse& resp,
                                     const security::AuthContext& auth) {
    const char* reqId = req.identity.requestId;
    if (deps_.commandGateway == nullptr || deps_.wifiManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "NETWORK_UNAVAILABLE",
                                      "Network control unavailable", reqId);
        return;
    }
    char modeStr[16] = {0};
    if (req.body == nullptr ||
        JsonParser::getString(req.body, req.bodyLen, "mode", modeStr, sizeof(modeStr)) !=
            JsonParser::ParseStatus::JSON_OK) {
        ApiResponseHelper::writeError(resp, 400U, "INVALID_REQUEST",
                                      "Field 'mode' required (DISABLED, AP, STA, AP+STA)", reqId);
        return;
    }

    network::WiFiOperatingMode targetMode = network::WiFiOperatingMode::STATION;
    if (strcmp(modeStr, "DISABLED") == 0 || strcmp(modeStr, "OFF") == 0) {
        targetMode = network::WiFiOperatingMode::WIFI_DISABLED;
    } else if (strcmp(modeStr, "AP") == 0 || strcmp(modeStr, "ACCESS_POINT") == 0) {
        targetMode = network::WiFiOperatingMode::ACCESS_POINT;
    } else if (strcmp(modeStr, "STA") == 0 || strcmp(modeStr, "STATION") == 0) {
        targetMode = network::WiFiOperatingMode::STATION;
    } else if (strcmp(modeStr, "AP+STA") == 0 || strcmp(modeStr, "AP_STA") == 0 ||
               strcmp(modeStr, "AP_STATION") == 0) {
        targetMode = network::WiFiOperatingMode::AP_STATION;
    } else {
        ApiResponseHelper::writeError(resp, 422U, "INVALID_WIFI_MODE",
                                      "Unsupported mode (use DISABLED, AP, STA, or AP+STA)", reqId);
        return;
    }

    // Resource admission gate for AP+STA (never starve Core 1 or TLS on 0 B PSRAM)
    if (targetMode == network::WiFiOperatingMode::AP_STATION && deps_.resourceManager != nullptr) {
        const resources::ResourceTelemetrySnapshot rs = deps_.resourceManager->getSnapshot();
        if (rs.pressureState == resources::ResourcePressureState::PRESSURE_HIGH ||
            rs.pressureState == resources::ResourcePressureState::PRESSURE_CRITICAL ||
            rs.freeInternalHeapBytes < app_config::WIFI_AP_STA_MIN_FREE_HEAP_BYTES ||
            rs.activeProfile == resources::OperatingProfile::MOBILE) {
            ApiResponseHelper::writeError(
                resp, 503U, "RESOURCE_RESTRICTED",
                "Insufficient free heap or BLE active for simultaneous AP+STA mode", reqId);
            return;
        }
    }

    commands::GatewayCommand cmd{};
    cmd.type           = commands::GatewayCommandType::GCMD_NETWORK_SET_MODE;
    cmd.source         = commands::GatewayCommandSource::GSRC_REST_API;
    cmd.auth           = auth;
    cmd.targetWifiMode = static_cast<uint8_t>(targetMode);

    char ssid[33] = {0};
    char pass[65] = {0};
    const bool hasSsid =
        (JsonParser::getString(req.body, req.bodyLen, "staSsid", ssid, sizeof(ssid)) ==
         JsonParser::ParseStatus::JSON_OK);
    const bool hasPass =
        (JsonParser::getString(req.body, req.bodyLen, "staPassword", pass, sizeof(pass)) ==
         JsonParser::ParseStatus::JSON_OK);
    if (hasSsid || hasPass) {
        if (!network::NetworkConfigStore::validateStaCredentials(ssid, pass)) {
            auth::CryptoRng::secureZero(pass, sizeof(pass));
            ApiResponseHelper::writeError(
                resp, 422U, "INVALID_WIFI_CREDENTIALS",
                "staSsid (1-32 chars) and staPassword (8-63 WPA2 chars) required", reqId);
            return;
        }
        strncpy(cmd.staSsid, ssid, sizeof(cmd.staSsid) - 1U);
        strncpy(cmd.staPassword, pass, sizeof(cmd.staPassword) - 1U);
        auth::CryptoRng::secureZero(pass, sizeof(pass));
    }

    const commands::CommandSubmitOutcome out = deps_.commandGateway->submit(cmd);
    auth::CryptoRng::secureZero(cmd.staPassword, sizeof(cmd.staPassword));
    if (!out.accepted) {
        ApiResponseHelper::writeError(resp, out.httpStatus, out.errorCode, out.message, reqId);
        return;
    }

    const network::NetworkTelemetrySnapshot nt = deps_.wifiManager->getTelemetrySnapshot();
    char apUrl[32];
    snprintf(apUrl, sizeof(apUrl), "https://%s", nt.apIp[0] != '\0' ? nt.apIp : "192.168.4.1");

    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("commandId", out.commandId);
    w.keyString("status", commands::gatewayCommandStateToStr(out.state));
    w.keyString("targetMode", network::wifiModeToStr(targetMode));
    w.keyString("directApUrl", apUrl);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 202U, reqId, getCurrentConfigRevision());
}

// ============================================================================
// Section 22: System Diagnostics Endpoints (Never fabricates CPU utilization!)
// ============================================================================

void ApiRouter::handleGetSystemHealth(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyUInt("uptimeSec", deps_.clock != nullptr ? (deps_.clock->millis() / 1000UL) : 0UL);
    w.keyBool("cpuUtilizationSupported", false);
    w.keyNull("cpuUtilizationPct");
    if (deps_.safetyManager != nullptr) {
        const safety::SafetyTelemetrySnapshot st = deps_.safetyManager->getTelemetrySnapshot();
        w.keyUInt("freeHeapBytes", st.freeHeapBytes);
        w.keyUInt("minFreeHeapBytes", st.minFreeHeapBytes);
        w.keyUInt("lastLoopDurationUs", st.lastLoopDurationUs);
        w.keyUInt("maxLoopDurationUs", st.maxLoopDurationUs);
        w.keyUInt("missedLoopDeadlines", st.missedLoopDeadlines);
        w.keyBool("watchdogEnabled", st.watchdogEnabled);
        w.keyUInt("lastShutdownLatencyUs", st.lastShutdownLatencyUs);
    }
    if (deps_.resourceManager != nullptr) {
        const resources::ResourceTelemetrySnapshot rs = deps_.resourceManager->getSnapshot();
        w.keyUInt("largestFreeBlockBytes", rs.largestFreeBlockBytes);
        w.keyUInt("psramSizeBytes", rs.psramSizeBytes);
        w.keyString("resourcePressure", resources::resourcePressureToStr(rs.pressureState));
        w.keyString("systemReadiness", resources::systemReadinessToStr(rs.readinessState));
        w.keyString("operatingProfile", resources::operatingProfileToStr(rs.activeProfile));
    }
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetSystemTasks(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyBool("cpuUtilizationSupported", false);
    if (deps_.taskManager != nullptr) {
        const tasks::MulticoreDiagnosticsSnapshot d = deps_.taskManager->getDiagnostics();
        w.keyBool("multicoreActive", d.multicoreActive);
        w.keyBool("fallbackMode", d.taskInitFailureFallback);
        w.key("tasks");
        w.beginArray();
        for (size_t i = 0U; i < static_cast<size_t>(tasks::TaskId::COUNT); ++i) {
            const tasks::TaskSpec& sp =
                tasks::getTaskSpec(static_cast<tasks::TaskId>(i));
            w.beginObject();
            w.keyString("name", sp.name);
            w.keyUInt("coreAffinity", d.tasks[i].coreAffinity);
            w.keyUInt("priority", sp.priority);
            w.keyUInt("stackBytes", sp.stackBytes);
            w.keyUInt("stackHighWaterFreeBytes", d.tasks[i].stackHighWaterFreeBytes);
            w.keyUInt("lastExecDurationUs", d.tasks[i].lastExecDurationUs);
            w.keyUInt("missedDeadlines", d.tasks[i].missedDeadlines);
            w.endObject();
        }
        w.endArray();
    }
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetSystemStorage(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    if (deps_.storageManager != nullptr) {
        const storage::StorageTelemetrySnapshot st = deps_.storageManager->getTelemetrySnapshot();
        w.keyBool("kvReady", st.kvReady);
        w.keyBool("fsMounted", st.fsMounted);
        w.keyUInt("fsTotalBytes", st.totalCapacityBytes);
        w.keyUInt("fsUsedBytes", st.usedCapacityBytes);
        w.keyUInt("fsFreeBytes", st.availableCapacityBytes);
        w.keyUInt("totalHistoricalRecords", st.totalHistoricalRecords);
        w.keyUInt("pendingQueueDepth", static_cast<uint32_t>(st.pendingWriteCount));
        w.keyUInt("droppedNonCritical", st.droppedNonCriticalCount);
    }
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

void ApiRouter::handleGetSystemTime(const ApiRequest& req, ApiResponse& resp) {
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    if (deps_.timeService != nullptr) {
        const timesvc::TimeStampRecord ts = deps_.timeService->now();
        w.keyUInt("bootId", ts.bootId);
        w.keyUInt("monotonicMs", ts.monotonicMs);
        w.keyString("timeValidity",
                    ApiResponseHelper::timeValidityToApiStr(deps_.timeService->getValidity()));
        if (deps_.timeService->hasValidWallClock()) {
            w.keyUInt64("wallClockEpochSec", ts.wallClockEpochSec);
            w.keyUInt("syncAgeSec", deps_.timeService->getSyncAgeSec());
        } else {
            w.keyNull("wallClockEpochSec");
            w.keyNull("syncAgeSec");
        }
        w.keyInt("timezoneOffsetMinutes", deps_.timeService->getTimezoneOffsetMinutes());
    }
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, req.identity.requestId, getCurrentConfigRevision());
}

// ============================================================================
// Phase 13: Bounded Analytics Summary & Paginated CSV/JSON Export (Core 0)
// ============================================================================

void ApiRouter::handleGetAnalyticsSummary(const ApiRequest& req, ApiResponse& resp) {
#if !ENABLE_HISTORICAL_ANALYTICS
    ApiResponseHelper::writeError(resp, 501U, "FEATURE_DISABLED_IN_PROFILE",
                                  "Historical analytics disabled in this production profile",
                                  req.identity.requestId);
    return;
#else
    const char* reqId = req.identity.requestId;
    if (deps_.storageManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "STORAGE_UNAVAILABLE",
                                      "StorageManager unavailable", reqId);
        return;
    }

    char windowStr[20] = {0};
    const bool hasWindow =
        ApiResponseHelper::getQueryString(req.query, "window", windowStr, sizeof(windowStr));
    const bool synced = (deps_.timeService != nullptr && deps_.timeService->hasValidWallClock());

    // Bounded scan of up to 50 newest pump sessions using 5-record chunk buffer (zero heap!)
    const storage::HistoricalLogFile& sessionLog = deps_.storageManager->getSessionLog();
    const uint32_t totalSessions                 = sessionLog.getValidRecordCount();
    const uint32_t scanCap                       = (totalSessions < 50UL) ? totalSessions : 50UL;

    uint32_t completedDurations[50];
    size_t completedCount       = 0U;
    uint32_t interruptedCount   = 0UL;
    uint32_t abnormalCount      = 0UL;
    uint32_t incompleteCount    = 0UL;
    uint32_t verifiedCount      = 0UL;
    uint32_t minDurSec          = 0UL;
    uint32_t maxDurSec          = 0UL;
    uint64_t sumDurSec          = 0ULL;
    uint64_t totalRuntimeSec    = 0ULL;
    uint32_t earliestSeq        = 0UL;
    uint32_t latestSeq          = 0UL;
    bool hasSeqRange            = false;
    bool hasUnsyncedRecords     = false;

    uint32_t offset = 0UL;
    while (offset < scanCap) {
        const size_t need = ((scanCap - offset) < 5UL) ? static_cast<size_t>(scanCap - offset) : 5U;
        size_t readCount  = 0U;
        if (sessionLog.readPageFromNewest(offset, need, histChunk_, readCount) !=
                storage::StorageResult::SUCCESS ||
            readCount == 0U) {
            break;
        }
        for (size_t i = 0U; i < readCount; ++i) {
            const storage::HistoricalRecordEnvelope& env = histChunk_[i];
            if (!hasSeqRange) {
                latestSeq   = env.sequenceNumber;
                earliestSeq = env.sequenceNumber;
                hasSeqRange = true;
            } else {
                if (env.sequenceNumber < earliestSeq) {
                    earliestSeq = env.sequenceNumber;
                }
                if (env.sequenceNumber > latestSeq) {
                    latestSeq = env.sequenceNumber;
                }
            }
            if (env.timeValidity != timesvc::TimeValidity::VALID_SYNCED) {
                hasUnsyncedRecords = true;
            }
            storage::PersistedPumpSession ps{};
            if (storage::PersistedPumpSession::decode(env.payload, env.payloadLength, ps) !=
                storage::StorageResult::SUCCESS) {
                continue;
            }
            if (ps.durationKnown) {
                totalRuntimeSec += ps.monotonicDurationSec;
            }
            if (ps.physicalOperationVerified) {
                ++verifiedCount;
            }
            if (env.dataQuality == storage::DataQuality::INCOMPLETE) {
                ++incompleteCount;
            }
            if (ps.interrupted) {
                ++interruptedCount;
            }
            if (ps.normalCompletion && ps.durationKnown && ps.monotonicDurationSec > 0UL) {
                if (completedCount == 0U || ps.monotonicDurationSec < minDurSec) {
                    minDurSec = ps.monotonicDurationSec;
                }
                if (ps.monotonicDurationSec > maxDurSec) {
                    maxDurSec = ps.monotonicDurationSec;
                }
                sumDurSec += ps.monotonicDurationSec;
                if (completedCount < 50U) {
                    completedDurations[completedCount++] = ps.monotonicDurationSec;
                }
            } else if (!ps.normalCompletion && !ps.interrupted) {
                ++abnormalCount;
            }
        }
        offset += static_cast<uint32_t>(readCount);
        if (readCount < need) {
            break;
        }
    }

    // Insertion sort <= 50 durations for exact median & abnormal outlier detection
    for (size_t i = 1U; i < completedCount; ++i) {
        const uint32_t key = completedDurations[i];
        size_t j           = i;
        while (j > 0U && completedDurations[j - 1U] > key) {
            completedDurations[j] = completedDurations[j - 1U];
            --j;
        }
        completedDurations[j] = key;
    }
    const uint32_t medianDurSec =
        (completedCount > 0U) ? completedDurations[completedCount / 2U] : 0UL;
    const uint32_t avgDurSec =
        (completedCount > 0U) ? static_cast<uint32_t>(sumDurSec / completedCount) : 0UL;
    if (medianDurSec > 0UL) {
        for (size_t i = 0U; i < completedCount; ++i) {
            if (completedDurations[i] > (medianDurSec * 2UL)) {
                ++abnormalCount;
            }
        }
    }

    // Bounded scan of up to 30 newest consumption observations
    const storage::HistoricalLogFile& consLog = deps_.storageManager->getConsumptionLog();
    const uint32_t totalCons                  = consLog.getValidRecordCount();
    const uint32_t consCap                    = (totalCons < 30UL) ? totalCons : 30UL;
    float sumDepletionLiters                  = 0.0f;
    uint32_t volumetricObsCount               = 0UL;
    uint32_t floatIntervalObsCount            = 0UL;
    uint32_t consOffset                       = 0UL;
    while (consOffset < consCap) {
        const size_t need =
            ((consCap - consOffset) < 5UL) ? static_cast<size_t>(consCap - consOffset) : 5U;
        size_t readCount = 0U;
        if (consLog.readPageFromNewest(consOffset, need, histChunk_, readCount) !=
                storage::StorageResult::SUCCESS ||
            readCount == 0U) {
            break;
        }
        for (size_t i = 0U; i < readCount; ++i) {
            storage::PersistedConsumptionObservation co{};
            if (storage::PersistedConsumptionObservation::decode(
                    histChunk_[i].payload, histChunk_[i].payloadLength, co) !=
                storage::StorageResult::SUCCESS) {
                continue;
            }
            if (co.floatIntervalOnly) {
                ++floatIntervalObsCount;
            } else if (co.observedNetVolumeReductionLiters.hasValue()) {
                sumDepletionLiters += co.observedNetVolumeReductionLiters.valueOr(0.0f);
                ++volumetricObsCount;
            }
        }
        consOffset += static_cast<uint32_t>(readCount);
        if (readCount < need) {
            break;
        }
    }

    const bool isFloatOnly =
        (deps_.sensorManager != nullptr &&
         deps_.sensorManager->getConfig().primaryType == sensors::SensorType::FLOAT_SWITCH);
    const bool allVerified = (scanCap > 0UL && verifiedCount == scanCap);
    const stats::EnergyEstimateResult energy =
        stats::EnergyEstimator::estimate(energyConfig_, totalRuntimeSec, allVerified);

    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("window", hasWindow ? windowStr : "recent");
    w.keyBool("calendarAggregationAvailable", synced);
    w.keyBool("hasUnsyncedRecords", hasUnsyncedRecords);
    w.keyUInt("sessionsScanned", offset);
    w.keyUInt("totalSessionsStored", totalSessions);
    w.keyUInt("completedSessions", static_cast<uint32_t>(completedCount));
    w.keyUInt("interruptedSessions", interruptedCount);
    w.keyUInt("abnormalSessions", abnormalCount);
    w.keyUInt("incompleteSessions", incompleteCount);
    w.keyUInt64("totalCommandedRuntimeSec", totalRuntimeSec);
    w.keyBool("runtimePhysicallyVerified", allVerified);
    if (completedCount > 0U) {
        w.keyUInt("minFillingDurationSec", minDurSec);
        w.keyUInt("avgFillingDurationSec", avgDurSec);
        w.keyUInt("medianFillingDurationSec", medianDurSec);
        w.keyUInt("maxFillingDurationSec", maxDurSec);
    } else {
        w.keyNull("minFillingDurationSec");
        w.keyNull("avgFillingDurationSec");
        w.keyNull("medianFillingDurationSec");
        w.keyNull("maxFillingDurationSec");
    }
    if (hasSeqRange) {
        w.keyUInt("earliestSequence", earliestSeq);
        w.keyUInt("latestSequence", latestSeq);
    } else {
        w.keyNull("earliestSequence");
        w.keyNull("latestSequence");
    }
    w.keyBool("volumetricDepletionAvailable", !isFloatOnly && volumetricObsCount > 0UL);
    w.keyOptionalFloat("observedNetDepletionLiters", !isFloatOnly && volumetricObsCount > 0UL,
                       sumDepletionLiters, 1U);
    w.keyUInt("volumetricObservationCount", volumetricObsCount);
    w.keyUInt("floatIntervalObservationCount", floatIntervalObsCount);

    w.key("energy");
    w.beginObject();
    w.keyBool("energyAvailable", energy.energyValid);
    w.keyBool("costAvailable", energy.costValid);
    w.keyBool("isEstimated", true);
    w.keyBool("electricalSensingAvailable", false);
    w.keyString("powerBasis", stats::energyMethodToStr(energy.method));
    w.keyString("runtimeBasis", energy.runtimeVerified ? "verified_runtime" : "commanded_runtime");
    w.keyString("unavailableReason",
                energy.unavailableReason != nullptr ? energy.unavailableReason : "");
    w.keyOptionalFloat("effectivePowerKw", energy.energyValid, energy.effectivePowerKw, 3U);
    w.keyOptionalFloat("estimatedEnergyKwh", energy.energyValid, energy.estimatedKwh, 3U);
    w.keyOptionalFloat("estimatedCost", energy.costValid, energy.estimatedCost, 2U);
    w.keyString("currencyCode", energyConfig_.currencyCode);
    w.endObject();
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
#endif  // ENABLE_HISTORICAL_ANALYTICS
}

void ApiRouter::handleGetExport(const ApiRequest& req, ApiResponse& resp,
                                storage::HistoricalRecordType type) {
#if !ENABLE_HISTORICAL_EXPORT
    (void)type;
    ApiResponseHelper::writeError(resp, 501U, "FEATURE_DISABLED_IN_PROFILE",
                                  "Bulk historical export disabled in this production profile",
                                  req.identity.requestId);
    return;
#else
    const char* reqId = req.identity.requestId;
    if (deps_.resourceManager != nullptr && !deps_.resourceManager->allowHistoricalExport()) {
        deps_.resourceManager->recordRestrictionApplied();
        ApiResponseHelper::writeError(
            resp, 503U, "RESOURCE_RESTRICTED",
            "Historical export deferred under current memory pressure or operating profile", reqId,
            "resource_pressure_active");
        return;
    }
    if (deps_.storageManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "STORAGE_UNAVAILABLE",
                                      "StorageManager unavailable", reqId);
        return;
    }

    char fmt[12] = "json";
    ApiResponseHelper::getQueryString(req.query, "format", fmt, sizeof(fmt));
    const bool isCsv = (strcmp(fmt, "csv") == 0);
    if (!isCsv && strcmp(fmt, "json") != 0) {
        ApiResponseHelper::writeError(resp, 422U, "INVALID_EXPORT_FORMAT",
                                      "format must be json or csv", reqId);
        return;
    }

    if (!isCsv) {
        // JSON export reuses bounded cursor-paginated handleGetHistory (limit <= 20, zero secrets)
        handleGetHistory(req, resp, type);
        return;
    }

    uint32_t limit  = static_cast<uint32_t>(app_config::HISTORY_DEFAULT_PAGE_LIMIT);
    uint32_t cursor = 0UL;
    if (ApiResponseHelper::getQueryUInt(req.query, "limit", limit)) {
        if (limit == 0UL || limit > app_config::HISTORY_MAX_PAGE_LIMIT) {
            ApiResponseHelper::writeError(resp, 422U, "INVALID_PAGE_LIMIT",
                                          "limit must be within 1..20", reqId);
            return;
        }
    }
    // Phase 14 Resource Pressure Admission Control: cap page size cleanly under memory pressure
    if (deps_.resourceManager != nullptr) {
        limit = static_cast<uint32_t>(
            deps_.resourceManager->getEffectiveHistoryPageLimit(static_cast<uint8_t>(limit)));
    }
    ApiResponseHelper::getQueryUInt(req.query, "cursor", cursor);

    const storage::HistoricalLogFile* logFile = nullptr;
    switch (type) {
        case storage::HistoricalRecordType::PUMP_SESSION:
            logFile = &deps_.storageManager->getSessionLog();
            break;
        case storage::HistoricalRecordType::WATER_LEVEL:
            logFile = &deps_.storageManager->getWaterLevelLog();
            break;
        case storage::HistoricalRecordType::FLOAT_TRANSITION:
            logFile = &deps_.storageManager->getFloatTransitionLog();
            break;
        case storage::HistoricalRecordType::CONSUMPTION_OBSERVATION:
            logFile = &deps_.storageManager->getConsumptionLog();
            break;
        case storage::HistoricalRecordType::FAULT_RECORD:
            logFile = &deps_.storageManager->getFaultLog();
            break;
        default:
            break;
    }
    if (logFile == nullptr) {
        ApiResponseHelper::writeError(resp, 404U, "EXPORT_COLLECTION_NOT_FOUND",
                                      "Unknown export collection", reqId);
        return;
    }

    size_t pos        = 0U;
    const size_t cap  = resp.bodyCap;
    char* out         = resp.bodyBuf;
    const int hdrLen  = snprintf(
        out, cap,
        "# tankview_export,collection=%s,cursor=%lu,limit=%lu,sanitized=true\n"
        "recordId,sequence,bootId,monotonicMs,timestamp,timeValidity,configRevision,calRevision,dataQuality,summary\n",
        storage::historicalRecordTypeToStr(type), static_cast<unsigned long>(cursor),
        static_cast<unsigned long>(limit));
    if (hdrLen > 0 && static_cast<size_t>(hdrLen) < cap) {
        pos = static_cast<size_t>(hdrLen);
    }

    const uint32_t totalRecords = logFile->getValidRecordCount();
    uint32_t scannedOffset      = cursor;
    uint32_t emitted            = 0UL;
    while (emitted < limit && scannedOffset < totalRecords && pos + 128U < cap) {
        const size_t need = (limit - emitted < 5UL) ? static_cast<size_t>(limit - emitted) : 5U;
        size_t readCount  = 0U;
        if (logFile->readPageFromNewest(scannedOffset, need, histChunk_, readCount) !=
                storage::StorageResult::SUCCESS ||
            readCount == 0U) {
            break;
        }
        for (size_t i = 0U; i < readCount && emitted < limit && pos + 128U < cap; ++i) {
            ++scannedOffset;
            const storage::HistoricalRecordEnvelope& env = histChunk_[i];
            char rawSummary[64]                          = {0};
            if (type == storage::HistoricalRecordType::PUMP_SESSION) {
                storage::PersistedPumpSession ps{};
                if (storage::PersistedPumpSession::decode(env.payload, env.payloadLength, ps) ==
                    storage::StorageResult::SUCCESS) {
                    snprintf(rawSummary, sizeof(rawSummary), "session=%lu;dur=%lu;ok=%d",
                             static_cast<unsigned long>(ps.sessionId),
                             static_cast<unsigned long>(ps.monotonicDurationSec),
                             ps.normalCompletion ? 1 : 0);
                }
            } else if (type == storage::HistoricalRecordType::FAULT_RECORD) {
                storage::PersistedFaultRecord fr{};
                if (storage::PersistedFaultRecord::decode(env.payload, env.payloadLength, fr) ==
                    storage::StorageResult::SUCCESS) {
                    snprintf(rawSummary, sizeof(rawSummary), "%s",
                             fault::getFaultMetadata(fr.code).shortName);
                }
            } else if (type == storage::HistoricalRecordType::WATER_LEVEL) {
                storage::PersistedWaterLevelRecord wl{};
                if (storage::PersistedWaterLevelRecord::decode(env.payload, env.payloadLength,
                                                               wl) ==
                    storage::StorageResult::SUCCESS) {
                    if (wl.waterLevelPct.hasValue()) {
                        snprintf(rawSummary, sizeof(rawSummary), "pct=%.1f",
                                 static_cast<double>(wl.waterLevelPct.valueOr(0.0f)));
                    } else {
                        snprintf(rawSummary, sizeof(rawSummary), "pct=unavailable");
                    }
                }
            } else if (type == storage::HistoricalRecordType::FLOAT_TRANSITION) {
                storage::PersistedFloatTransitionRecord ft{};
                if (storage::PersistedFloatTransitionRecord::decode(env.payload, env.payloadLength,
                                                                    ft) ==
                    storage::StorageResult::SUCCESS) {
                    snprintf(rawSummary, sizeof(rawSummary), "from=%d;to=%d",
                             ft.previousState ? 1 : 0, ft.newState ? 1 : 0);
                }
            } else if (type == storage::HistoricalRecordType::CONSUMPTION_OBSERVATION) {
                storage::PersistedConsumptionObservation co{};
                if (storage::PersistedConsumptionObservation::decode(env.payload, env.payloadLength,
                                                                     co) ==
                    storage::StorageResult::SUCCESS) {
                    if (co.observedNetVolumeReductionLiters.hasValue()) {
                        snprintf(rawSummary, sizeof(rawSummary), "deltaL=%.1f",
                                 static_cast<double>(
                                     co.observedNetVolumeReductionLiters.valueOr(0.0f)));
                    } else {
                        snprintf(rawSummary, sizeof(rawSummary), "float_interval_only");
                    }
                }
            }
            char safeSummary[80] = {0};
            stats::EnergyEstimator::sanitizeCsvCell(rawSummary, safeSummary, sizeof(safeSummary));

            char tsBuf[24] = "null";
            if (env.timeValidity == timesvc::TimeValidity::VALID_SYNCED &&
                env.wallClockEpochSec > 0ULL) {
                snprintf(tsBuf, sizeof(tsBuf), "%llu",
                         static_cast<unsigned long long>(env.wallClockEpochSec));
            }
            const int n = snprintf(
                out + pos, cap - pos, "%lu,%lu,%lu,%lu,%s,%s,%lu,%lu,%s,%s\n",
                static_cast<unsigned long>(env.recordId),
                static_cast<unsigned long>(env.sequenceNumber),
                static_cast<unsigned long>(env.bootId),
                static_cast<unsigned long>(env.monotonicMs), tsBuf,
                ApiResponseHelper::timeValidityToApiStr(env.timeValidity),
                static_cast<unsigned long>(env.configRevision),
                static_cast<unsigned long>(env.calibrationRevision),
                dataQualityToApiStr(env.dataQuality), safeSummary);
            if (n > 0 && pos + static_cast<size_t>(n) < cap) {
                pos += static_cast<size_t>(n);
                ++emitted;
            } else {
                break;
            }
        }
        if (readCount < need) {
            break;
        }
    }

    resp.httpStatus  = 200U;
    resp.contentType = "text/csv; charset=utf-8";
    resp.bodyLen     = pos;
#endif  // ENABLE_HISTORICAL_EXPORT
}

// ============================================================================
// Phase 14: Runtime Resource Diagnostics & Operating Profile Endpoints
// ============================================================================

void ApiRouter::handleGetSystemResources(const ApiRequest& req, ApiResponse& resp) {
    const char* reqId = req.identity.requestId;
    if (deps_.resourceManager == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "RESOURCE_MANAGER_UNAVAILABLE",
                                      "ResourceManager unavailable", reqId);
        return;
    }
    const resources::ResourceTelemetrySnapshot rs = deps_.resourceManager->getSnapshot();
    const features::CompileTimeFeatureMask ft     = features::getCompileTimeFeatures();

    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("resourcePressure", resources::resourcePressureToStr(rs.pressureState));
    w.keyString("operatingProfile", resources::operatingProfileToStr(rs.activeProfile));
    w.keyString("systemReadiness", resources::systemReadinessToStr(rs.readinessState));
    w.keyBool("criticalControlProtected", rs.criticalControlProtected);

    w.key("hardware");
    w.beginObject();
    w.keyString("chipModel", rs.chipModel != nullptr ? rs.chipModel : "ESP32");
    w.keyUInt("chipRevision", rs.chipRevision);
    w.keyUInt("chipCores", rs.chipCores);
    w.keyUInt("cpuFreqMhz", rs.cpuFreqMhz);
    w.keyUInt("physicalFlashBytes", rs.physicalFlashBytes);
    w.keyUInt("appPartitionBytes", rs.appPartitionBytes);
    w.keyUInt("sketchSizeBytes", rs.sketchSizeBytes);
    w.keyUInt("psramSizeBytes", rs.psramSizeBytes);
    w.keyUInt("freePsramBytes", rs.freePsramBytes);
    w.endObject();

    w.key("heap");
    w.beginObject();
    w.keyUInt("totalHeapBytes", rs.totalHeapBytes);
    w.keyUInt("freeInternalHeapBytes", rs.freeInternalHeapBytes);
    w.keyUInt("minFreeHeapBytes", rs.minFreeHeapBytes);
    w.keyUInt("largestFreeBlockBytes", rs.largestFreeBlockBytes);
    w.keyUInt("fragmentationPct", rs.fragmentationPct);
    w.keyUInt("minTaskStackFreeBytes", rs.minTaskStackFreeBytes);
    w.endObject();

    w.key("admission");
    w.beginObject();
    w.keyBool("allowNewWsClients", rs.allowNewWsClients);
    w.keyBool("allowHistoricalExport", rs.allowHistoricalExport);
    w.keyBool("allowBackgroundTraining", rs.allowBackgroundTraining);
    w.keyUInt("effectiveHistoryPageLimit", rs.effectiveHistoryPageLimit);
    w.keyUInt("telemetryIntervalMultiplier", rs.telemetryIntervalMultiplier);
    w.keyUInt("allocationFailures", rs.allocationFailures);
    w.keyUInt("queueSaturationEvents", rs.queueSaturationEvents);
    w.keyUInt("restrictionEvents", rs.restrictionEvents);
    w.endObject();

    w.key("compileFeatures");
    w.beginObject();
    w.keyBool("webServer", ft.webServer);
    w.keyBool("webSocket", ft.webSocket);
    w.keyBool("historicalAnalytics", ft.historicalAnalytics);
    w.keyBool("historicalExport", ft.historicalExport);
    w.keyBool("extendedDiagnostics", ft.extendedDiagnostics);
    w.keyBool("ble", ft.ble);
    w.keyBool("firebase", ft.firebase);
    w.keyBool("ota", ft.ota);
    w.endObject();

    // Phase 15: Non-secret BLE runtime status (never exposes passkeys or session secrets!)
    w.key("ble");
    w.beginObject();
#if ENABLE_BLE
    if (deps_.bleManager != nullptr) {
        const ble::BleDiagnosticsSnapshot bd = deps_.bleManager->getDiagnostics();
        w.keyBool("available", bd.compiledEnabled);
        w.keyBool("enabled", bd.initialized);
        w.keyBool("advertising", bd.advertising);
        w.keyBool("connected", bd.connected);
        w.keyUInt("connectedClients", bd.connectedCount);
        w.keyBool("pairingWindowOpen", bd.pairingWindowOpen);
        w.keyUInt("pairingRemainingSec", bd.pairingRemainingSec);
        w.keyBool("resourceRestricted", bd.resourceRestricted);
        w.keyString("state", ble::bleLifecycleStateToStr(bd.state));
        w.keyString("advertisingName", bd.advertisingName);
        w.keyUInt("bondCount", bd.bondCount);
        w.keyUInt("maxBonds", bd.maxBonds);
        w.keyUInt("negotiatedMtu", bd.negotiatedMtu);
    } else
#endif
    {
        w.keyBool("available", ft.ble);
        w.keyBool("enabled", false);
        w.keyBool("advertising", false);
        w.keyBool("connected", false);
        w.keyUInt("connectedClients", 0UL);
        w.keyBool("pairingWindowOpen", false);
        w.keyUInt("pairingRemainingSec", 0UL);
        w.keyBool("resourceRestricted", false);
        w.keyString("state", "DISABLED");
        w.keyString("advertisingName", "");
        w.keyUInt("bondCount", 0UL);
        w.keyUInt("maxBonds", app_config::BLE_MAX_BONDS);
        w.keyUInt("negotiatedMtu", app_config::BLE_DEFAULT_ATT_MTU);
    }
    w.endObject();

    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
}

void ApiRouter::handleGetSystemProfile(const ApiRequest& req, ApiResponse& resp) {
    const char* reqId = req.identity.requestId;
    const resources::OperatingProfile active =
        deps_.appCoordinator != nullptr ? deps_.appCoordinator->getActiveProfile()
                                        : resources::OperatingProfile::LOCAL_WEB;
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("activeProfile", resources::operatingProfileToStr(active));
    w.key("supportedProfiles");
    w.beginArray();
    w.valueString("STANDALONE");
#if ENABLE_WEB_SERVER
    w.valueString("LOCAL_WEB");
#endif
#if ENABLE_BLE
    w.valueString("MOBILE");
#endif
    w.endArray();
    w.key("futureProfiles");
    w.beginArray();
#if !ENABLE_BLE
    w.valueString("MOBILE");
#endif
    w.valueString("CONNECTED");
    w.valueString("FULL");
    w.endArray();
    w.keyBool("autoStartsPumpOnChange", false);
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
}

void ApiRouter::handlePutSystemProfile(const ApiRequest& req, ApiResponse& resp) {
    const char* reqId = req.identity.requestId;
    if (!validateJsonBody(req, resp, reqId)) {
        return;
    }
    if (deps_.appCoordinator == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "COORDINATOR_UNAVAILABLE",
                                      "ApplicationCoordinator unavailable", reqId);
        return;
    }
    char profStr[24] = {0};
    if (JsonParser::getString(req.body, req.bodyLen, "profile", profStr, sizeof(profStr)) !=
        JsonParser::ParseStatus::JSON_OK) {
        ApiResponseHelper::writeError(resp, 422U, "MISSING_PROFILE", "profile field required",
                                      reqId);
        return;
    }
    resources::OperatingProfile target = resources::OperatingProfile::FULL;
    bool parsed                        = true;
    if (strcmp(profStr, "STANDALONE") == 0) {
        target = resources::OperatingProfile::STANDALONE;
    } else if (strcmp(profStr, "LOCAL_WEB") == 0) {
        target = resources::OperatingProfile::LOCAL_WEB;
    } else if (strcmp(profStr, "MOBILE") == 0) {
        target = resources::OperatingProfile::MOBILE;
    } else if (strcmp(profStr, "CONNECTED") == 0) {
        target = resources::OperatingProfile::CONNECTED;
    } else if (strcmp(profStr, "FULL") == 0) {
        target = resources::OperatingProfile::FULL;
    } else {
        parsed = false;
    }
    if (!parsed) {
        ApiResponseHelper::writeError(resp, 422U, "INVALID_PROFILE", "Unknown operating profile",
                                      reqId);
        return;
    }

    const resources::ProfileChangeResult r = deps_.appCoordinator->requestProfileChange(target);
    if (!r.accepted) {
        ApiResponseHelper::writeError(resp, 501U, r.errorCode != nullptr ? r.errorCode : "PROFILE_UNAVAILABLE",
                                      r.message != nullptr ? r.message : "Profile unavailable",
                                      reqId);
        return;
    }

    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    ApiResponseHelper::beginSuccess(w);
    w.beginObject();
    w.keyString("activeProfile", resources::operatingProfileToStr(r.activeProfile));
    w.keyBool("autoStartsPumpOnChange", false);
    w.keyString("message", r.message != nullptr ? r.message : "Updated");
    w.endObject();
    ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
}

}  // namespace api
}  // namespace tankview
#endif
