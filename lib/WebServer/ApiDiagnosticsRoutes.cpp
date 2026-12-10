#include "ApiRouter.h"
#include "feature_config.h"

#include <string.h>

#include "ApiResponse.h"

#if ENABLE_EXTENDED_DIAGNOSTICS && !ENABLE_WEB_READONLY_MONITOR
#include <stdio.h>
#include <stdlib.h>

#include "JsonCodec.h"
#include "PredictiveMaintenanceEngine.h"
#include "RateLimiter.h"
#include "SafetyManager.h"
#include "TimeService.h"
#endif

namespace tankview {
namespace api {

#if ENABLE_EXTENDED_DIAGNOSTICS && !ENABLE_WEB_READONLY_MONITOR

namespace {

void writeFindingJson(JsonWriter& w, const maintenance::DiagnosticFinding& f) {
    const auto desc = maintenance::getDiagnosticDescriptor(f.code);
    w.beginObject();
    w.keyUInt("findingId", f.findingId);
    w.keyString("code", desc.shortCode);
    w.keyString("category", maintenance::diagCategoryToStr(f.category));
    w.keyString("classification", maintenance::diagClassificationToStr(desc.classification));
    w.keyString("severity", maintenance::diagSeverityToStr(f.severity));
    w.keyString("confidence", maintenance::diagConfidenceToStr(f.confidence));
    w.keyString("status", maintenance::findingStatusToStr(f.status));
    w.keyUInt("firstObservedSec", f.firstObservedSec);
    w.keyUInt("lastObservedSec", f.lastObservedSec);
    w.keyUInt("observationCount", f.observationCount);
    w.keyFloat("baselineValue", f.baselineValue, 2U);
    w.keyFloat("currentValue", f.currentValue, 2U);
    w.keyFloat("deviationPct", f.deviationPct, 1U);
    w.keyString("suspectedCauses", desc.suspectedCauses);
    w.keyString("recommendedAction", desc.recommendation);
    w.keyString("requiredVerification", desc.requiredVerification);
    w.keyUInt("configRevision", f.configRevision);
    w.keyUInt("modelRevision", f.modelRevision);
    w.keyBool("safetyEvaluationRequested", f.safetyEvaluationRequested);
    w.endObject();
}

void writeCapabilitiesJson(JsonWriter& w, const maintenance::DiagnosticCapabilityProfile& c) {
    w.beginObject();
    w.keyString("pumpPerformanceMonitoring", maintenance::capabilityStateToStr(c.pumpPerformanceMonitoring));
    w.keyString("abnormalDepletionAnalysis", maintenance::capabilityStateToStr(c.abnormalDepletionAnalysis));
    w.keyString("excessiveCyclingDetection", maintenance::capabilityStateToStr(c.excessiveCyclingDetection));
    w.keyString("sensorDegradationDiagnostics", maintenance::capabilityStateToStr(c.sensorDegradationDiagnostics));
    w.keyString("secondarySensorCrossCheck", maintenance::capabilityStateToStr(c.secondarySensorCrossCheck));
    w.keyString("timeOfDayPatternAnalysis", maintenance::capabilityStateToStr(c.timeOfDayPatternAnalysis));
    w.keyString("predictionResidualAnalysis", maintenance::capabilityStateToStr(c.predictionResidualAnalysis));
    w.keyString("motorCurrentMonitoring", maintenance::capabilityStateToStr(c.motorCurrentMonitoring));
    w.keyString("supplyVoltageMonitoring", maintenance::capabilityStateToStr(c.supplyVoltageMonitoring));
    w.keyString("electricalPowerMonitoring", maintenance::capabilityStateToStr(c.electricalPowerMonitoring));
    w.keyString("flowMeterVerification", maintenance::capabilityStateToStr(c.flowMeterVerification));
    w.keyString("motorTemperatureMonitoring", maintenance::capabilityStateToStr(c.motorTemperatureMonitoring));
    w.keyString("vibrationMonitoring", maintenance::capabilityStateToStr(c.vibrationMonitoring));
    w.keyString("contactorAuxiliaryFeedback", maintenance::capabilityStateToStr(c.contactorAuxiliaryFeedback));
    w.keyString("independentDryRunHardware", maintenance::capabilityStateToStr(c.independentDryRunHardware));
    w.keyString("sourceWaterSensing", maintenance::capabilityStateToStr(c.sourceWaterSensing));
    w.endObject();
}

}  // namespace

bool ApiRouter::dispatchDiagnosticsAndMaintenanceRoutes(const char* sub, const ApiRequest& req,
                                                        ApiResponse& resp) {
    if (strncmp(sub, "/diagnostics/", 13U) != 0 && strncmp(sub, "/maintenance/", 13U) != 0) {
        return false;
    }

    const char* reqId = req.identity.requestId;
    security::AuthContext auth{};
    const bool isMut = (req.method == HttpMethod::HTTP_M_POST ||
                        req.method == HttpMethod::HTTP_M_PUT ||
                        req.method == HttpMethod::HTTP_M_PATCH);

#if TANKVIEW_PROD_BUILD
    const security::EndpointAccessLevel accessLevel =
        security::EndpointAccessLevel::ACCESS_ADMINISTRATOR;
#else
    const security::EndpointAccessLevel accessLevel =
        isMut ? security::EndpointAccessLevel::ACCESS_AUTHENTICATED
              : security::EndpointAccessLevel::ACCESS_PUBLIC;
#endif
    if (!ensureAuthAndRate(
            req, resp, accessLevel, isMut,
            isMut ? ratelimit::RateLimitCategory::RL_CONFIG_MUTATION
                  : ratelimit::RateLimitCategory::RL_HTTP_GENERAL,
            auth)) {
        return true;
    }

    if (deps_.maintenanceEngine == nullptr) {
        ApiResponseHelper::writeError(resp, 503U, "MAINTENANCE_ENGINE_UNAVAILABLE",
                                      "PredictiveMaintenanceEngine unavailable", reqId);
        return true;
    }

    auto* eng = deps_.maintenanceEngine;

    // 1. GET /api/v1/diagnostics/status
    if (strcmp(sub, "/diagnostics/status") == 0 && req.method == HttpMethod::HTTP_M_GET) {
        const auto s = eng->getStatusSnapshot();
        JsonWriter w(resp.bodyBuf, resp.bodyCap);
        ApiResponseHelper::beginSuccess(w);
        w.beginObject();
        w.keyString("overallHealth", maintenance::healthIndicatorToStr(s.overallHealth));
        w.keyString("pumpHealth", maintenance::healthIndicatorToStr(s.pumpHealth));
        w.keyString("sensorHealth", maintenance::healthIndicatorToStr(s.sensorHealth));
        w.keyString("waterSystemHealth", maintenance::healthIndicatorToStr(s.waterSystemHealth));
        w.keyString("controllerHealth", maintenance::healthIndicatorToStr(s.controllerHealth));
        w.keyString("maintenanceHealth", maintenance::healthIndicatorToStr(s.maintenanceHealth));
        w.keyString("pumpBaselineReadiness", maintenance::baselineReadinessToStr(s.pumpBaselineReadiness));
        w.keyString("depletionBaselineReadiness", maintenance::baselineReadinessToStr(s.depletionBaselineReadiness));
        w.keyString("overallConfidence", maintenance::diagConfidenceToStr(s.overallConfidence));
        w.keyUInt("activeFindingCount", s.activeFindingCount);
        w.keyUInt("dueScheduleCount", s.dueScheduleCount);
        w.keyUInt("overdueScheduleCount", s.overdueScheduleCount);
        w.keyUInt("eligibleSessionsCount", s.eligibleSessionsCount);
        w.keyUInt("excludedSessionsCount", s.excludedSessionsCount);
        w.keyBool("resourceDeferred", s.resourceDeferred);
        w.keyBool("postMaintenanceVerifying", s.postMaintenanceVerifying);
        w.keyString("shortStatus", s.glcdShortStatus);
        w.keyBool("remainingUsefulLifeSupported", false);
        w.endObject();
        ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
        return true;
    }

    // 2. GET /api/v1/diagnostics/capabilities
    if (strcmp(sub, "/diagnostics/capabilities") == 0 && req.method == HttpMethod::HTTP_M_GET) {
        JsonWriter w(resp.bodyBuf, resp.bodyCap);
        ApiResponseHelper::beginSuccess(w);
        writeCapabilitiesJson(w, eng->getCapabilities());
        ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
        return true;
    }

    // 3. GET /api/v1/diagnostics/findings
    if (strcmp(sub, "/diagnostics/findings") == 0 && req.method == HttpMethod::HTTP_M_GET) {
        JsonWriter w(resp.bodyBuf, resp.bodyCap);
        ApiResponseHelper::beginSuccess(w);
        w.beginObject();
        w.key("findings");
        w.beginArray();
        const size_t n = eng->getFindingCount();
        for (size_t i = 0U; i < n; ++i) {
            const auto* f = eng->getFindingAt(i);
            if (f != nullptr) {
                writeFindingJson(w, *f);
            }
        }
        w.endArray();
        w.endObject();
        ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
        return true;
    }

    // 4. GET /api/v1/diagnostics/findings/{id} or POST /api/v1/diagnostics/findings/{id}/acknowledge
    if (strncmp(sub, "/diagnostics/findings/", 22U) == 0) {
        const char* idPart = sub + 22U;
        char*       endPtr = nullptr;
        const unsigned long fid = strtoul(idPart, &endPtr, 10);
        if (endPtr == idPart || fid == 0UL) {
            ApiResponseHelper::writeError(resp, 422U, "INVALID_FINDING_ID",
                                          "Invalid diagnostic finding ID", reqId);
            return true;
        }
        if (strcmp(endPtr, "/acknowledge") == 0 && req.method == HttpMethod::HTTP_M_POST) {
            if (!eng->acknowledgeFinding(static_cast<uint32_t>(fid))) {
                ApiResponseHelper::writeError(resp, 404U, "FINDING_NOT_FOUND",
                                              "Active finding ID not found", reqId);
                return true;
            }
            JsonWriter w(resp.bodyBuf, resp.bodyCap);
            ApiResponseHelper::beginSuccess(w);
            w.beginObject();
            w.keyUInt("findingId", static_cast<uint32_t>(fid));
            w.keyString("status", "ACKNOWLEDGED");
            w.keyBool("clearsUnderlyingCondition", false);
            w.endObject();
            ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
            return true;
        }
        if (*endPtr == '\0' && req.method == HttpMethod::HTTP_M_GET) {
            const auto* f = eng->findFindingById(static_cast<uint32_t>(fid));
            if (f == nullptr) {
                ApiResponseHelper::writeError(resp, 404U, "FINDING_NOT_FOUND",
                                              "Finding ID not found", reqId);
                return true;
            }
            JsonWriter w(resp.bodyBuf, resp.bodyCap);
            ApiResponseHelper::beginSuccess(w);
            writeFindingJson(w, *f);
            ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
            return true;
        }
    }

    // 5. GET /api/v1/diagnostics/pump-performance
    if (strcmp(sub, "/diagnostics/pump-performance") == 0 && req.method == HttpMethod::HTTP_M_GET) {
        const auto s = eng->getStatusSnapshot();
        JsonWriter w(resp.bodyBuf, resp.bodyCap);
        ApiResponseHelper::beginSuccess(w);
        w.beginObject();
        w.keyString("health", maintenance::healthIndicatorToStr(s.pumpHealth));
        w.keyString("baselineReadiness", maintenance::baselineReadinessToStr(s.pumpBaselineReadiness));
        w.keyString("fillDurationTrend", maintenance::trendDirectionToStr(s.fillDurationTrend));
        w.keyString("netFillRateTrend", maintenance::trendDirectionToStr(s.fillRateTrend));
        w.keyString("cyclingTrend", maintenance::trendDirectionToStr(s.cyclingTrend));
        w.keyUInt("eligibleSessions", s.eligibleSessionsCount);
        w.keyFloat("baselineFillDurationSec", s.baselineFillDurationSec, 1U);
        w.keyFloat("recentFillDurationSec", s.recentFillDurationSec, 1U);
        w.keyFloat("fillDurationDeviationPct", s.fillDurationDeviationPct, 1U);
        w.keyFloat("baselineNetFillRateLpm", s.baselineNetFillRateLpm, 2U);
        w.keyFloat("recentNetFillRateLpm", s.recentNetFillRateLpm, 2U);
        w.keyFloat("netFillRateDeviationPct", s.netFillRateDeviationPct, 1U);
        w.keyString("rateBasisNote", "observed_tank_net_accumulation_not_flow_meter");
        w.keyBool("pumpEfficiencySupported", false);
        w.endObject();
        ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
        return true;
    }

    // 6. GET /api/v1/diagnostics/sensor-performance
    if (strcmp(sub, "/diagnostics/sensor-performance") == 0 && req.method == HttpMethod::HTTP_M_GET) {
        const auto s = eng->getStatusSnapshot();
        JsonWriter w(resp.bodyBuf, resp.bodyCap);
        ApiResponseHelper::beginSuccess(w);
        w.beginObject();
        w.keyString("health", maintenance::healthIndicatorToStr(s.sensorHealth));
        w.keyFloat("baselineSensorNoise", static_cast<float>(eng->getBaselines().sensorNoise().longMean), 3U);
        w.keyFloat("recentSensorNoise", eng->getBaselines().sensorNoise().shortEwma, 3U);
        w.keyFloat("predictionMaeSec", s.predictionMaeSec, 2U);
        w.keyBool("autoRecalibrationEnabled", false);
        w.endObject();
        ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
        return true;
    }

    // 7. GET /api/v1/diagnostics/depletion
    if (strcmp(sub, "/diagnostics/depletion") == 0 && req.method == HttpMethod::HTTP_M_GET) {
        const auto s = eng->getStatusSnapshot();
        JsonWriter w(resp.bodyBuf, resp.bodyCap);
        ApiResponseHelper::beginSuccess(w);
        w.beginObject();
        w.keyString("health", maintenance::healthIndicatorToStr(s.waterSystemHealth));
        w.keyString("baselineReadiness", maintenance::baselineReadinessToStr(s.depletionBaselineReadiness));
        w.keyString("depletionTrend", maintenance::trendDirectionToStr(s.depletionTrend));
        w.keyFloat("baselineDepletionLph", s.baselineDepletionLph, 2U);
        w.keyFloat("recentDepletionLph", s.recentDepletionLph, 2U);
        w.keyString("classificationNote", "observed_pump_off_net_depletion_not_confirmed_leak");
        w.endObject();
        ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
        return true;
    }

    // 8. GET /api/v1/diagnostics/sabidude-summary (Section 40 — Structured Offline Assistant Payload)
    if (strcmp(sub, "/diagnostics/sabidude-summary") == 0 && req.method == HttpMethod::HTTP_M_GET) {
        const auto s = eng->getStatusSnapshot();
        JsonWriter w(resp.bodyBuf, resp.bodyCap);
        ApiResponseHelper::beginSuccess(w);
        w.beginObject();
        w.keyString("schemaVersion", "sabidude-diag-v1");
        w.keyBool("onDeviceLlm", false);
        w.keyBool("cloudRequiredForDiagnostics", false);
        w.keyString("overallHealth", maintenance::healthIndicatorToStr(s.overallHealth));
        w.keyString("shortStatus", s.glcdShortStatus);
        w.keyString("confidence", maintenance::diagConfidenceToStr(s.overallConfidence));
        w.keyUInt("activeSafetyFaults",
                  deps_.safetyManager != nullptr
                      ? static_cast<uint32_t>(deps_.safetyManager->getFaultManager().getActiveCount())
                      : 0UL);
        w.key("capabilities");
        writeCapabilitiesJson(w, eng->getCapabilities());
        w.key("activeFindings");
        w.beginArray();
        const size_t n = eng->getFindingCount();
        for (size_t i = 0U; i < n; ++i) {
            const auto* f = eng->getFindingAt(i);
            if (f != nullptr && f->status != maintenance::FindingStatus::FSTAT_RESOLVED &&
                f->status != maintenance::FindingStatus::FSTAT_INVALIDATED) {
                writeFindingJson(w, *f);
            }
        }
        w.endArray();
        w.endObject();
        ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
        return true;
    }

    // 9. GET /api/v1/maintenance/schedules
    if (strcmp(sub, "/maintenance/schedules") == 0 && req.method == HttpMethod::HTTP_M_GET) {
        JsonWriter w(resp.bodyBuf, resp.bodyCap);
        ApiResponseHelper::beginSuccess(w);
        w.beginObject();
        w.key("schedules");
        w.beginArray();
        for (uint8_t i = 0U; i < static_cast<uint8_t>(maintenance::MaintenanceCategory::MAINT_COUNT);
             ++i) {
            const auto* s =
                eng->getScheduler().getSchedule(static_cast<maintenance::MaintenanceCategory>(i));
            if (s != nullptr) {
                w.beginObject();
                w.keyString("category", maintenance::maintenanceCategoryToStr(s->category));
                w.keyBool("enabled", s->enabled);
                w.keyUInt("intervalRuntimeHours", s->intervalRuntimeHours);
                w.keyUInt("intervalStartCount", s->intervalStartCount);
                w.keyUInt("intervalCalendarDays", s->intervalCalendarDays);
                w.keyUInt("lastCompletedHours", s->lastCompletedHours);
                w.keyUInt("lastCompletedStarts", s->lastCompletedStarts);
                w.keyBool("due", s->due);
                w.keyBool("overdue", s->overdue);
                w.endObject();
            }
        }
        w.endArray();
        w.endObject();
        ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
        return true;
    }

    // 10. GET / POST /api/v1/maintenance/records
    if (strcmp(sub, "/maintenance/records") == 0) {
        if (req.method == HttpMethod::HTTP_M_GET) {
            JsonWriter w(resp.bodyBuf, resp.bodyCap);
            ApiResponseHelper::beginSuccess(w);
            w.beginObject();
            w.key("records");
            w.beginArray();
            const size_t n = eng->getScheduler().getRecordCount();
            for (size_t i = 0U; i < n; ++i) {
                const auto* r = eng->getScheduler().getRecordAt(i);
                if (r != nullptr) {
                    w.beginObject();
                    w.keyUInt("recordId", r->recordId);
                    w.keyString("category", maintenance::maintenanceCategoryToStr(r->category));
                    w.keyUInt("completedUptimeSec", r->completedUptimeSec);
                    w.keyUInt("operatingHoursAtService", r->operatingHoursAtService);
                    w.keyUInt("startCountAtService", r->startCountAtService);
                    w.keyUInt("relatedFindingId", r->relatedFindingId);
                    w.keyString("technicianId", r->technicianId);
                    w.keyString("notes", r->notes);
                    w.keyBool("verificationPending", r->verificationPending);
                    w.keyBool("improvementVerified", r->improvementVerified);
                    w.endObject();
                }
            }
            w.endArray();
            w.endObject();
            ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
            return true;
        }
        if (req.method == HttpMethod::HTTP_M_POST) {
            if (!validateJsonBody(req, resp, reqId)) {
                return true;
            }
            char catStr[32] = {0};
            char notes[48]  = {0};
            uint32_t relFinding = 0UL;
            if (JsonParser::getString(req.body, req.bodyLen, "category", catStr, sizeof(catStr)) !=
                JsonParser::ParseStatus::JSON_OK) {
                ApiResponseHelper::writeError(resp, 422U, "MISSING_CATEGORY",
                                              "category is required", reqId);
                return true;
            }
            (void)JsonParser::getString(req.body, req.bodyLen, "notes", notes, sizeof(notes));
            (void)JsonParser::getUInt(req.body, req.bodyLen, "relatedFindingId", relFinding);

            maintenance::MaintenanceCategory cat = maintenance::MaintenanceCategory::MAINT_COUNT;
            for (uint8_t i = 0U;
                 i < static_cast<uint8_t>(maintenance::MaintenanceCategory::MAINT_COUNT); ++i) {
                const auto candidate = static_cast<maintenance::MaintenanceCategory>(i);
                if (strcmp(catStr, maintenance::maintenanceCategoryToStr(candidate)) == 0) {
                    cat = candidate;
                    break;
                }
            }
            if (cat == maintenance::MaintenanceCategory::MAINT_COUNT) {
                ApiResponseHelper::writeError(resp, 422U, "INVALID_CATEGORY",
                                              "Unknown maintenance category", reqId);
                return true;
            }

            const bool synced =
                (deps_.timeService != nullptr && deps_.timeService->hasValidWallClock());
            const uint64_t epoch = synced ? deps_.timeService->now().wallClockEpochSec : 0ULL;
            uint32_t       recId = 0UL;
            if (!eng->recordMaintenance(cat, 0UL, 0UL, synced, epoch, relFinding,
                                        getCurrentConfigRevision(), auth.principalId, notes,
                                        recId)) {
                ApiResponseHelper::writeError(resp, 500U, "RECORD_FAILED",
                                              "Could not store maintenance record", reqId);
                return true;
            }
            JsonWriter w(resp.bodyBuf, resp.bodyCap);
            ApiResponseHelper::beginSuccess(w);
            w.beginObject();
            w.keyUInt("recordId", recId);
            w.keyString("category", maintenance::maintenanceCategoryToStr(cat));
            w.keyBool("verificationPending", true);
            w.keyBool("clearsSafetyLockout", false);
            w.endObject();
            ApiResponseHelper::endSuccess(w, resp, 201U, reqId, getCurrentConfigRevision());
            return true;
        }
    }

    ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Unsupported method", reqId);
    return true;
}

#elif !ENABLE_WEB_READONLY_MONITOR  // !ENABLE_EXTENDED_DIAGNOSTICS

bool ApiRouter::dispatchDiagnosticsAndMaintenanceRoutes(const char* sub, const ApiRequest& req,
                                                        ApiResponse& resp) {
    if (strncmp(sub, "/diagnostics", 12U) != 0 && strncmp(sub, "/maintenance", 12U) != 0) {
        return false;
    }
    ApiResponseHelper::writeError(
        resp, 501U, "FEATURE_DISABLED_IN_PROFILE",
        "Extended predictive maintenance diagnostics are disabled in this production profile",
        req.identity.requestId);
    return true;
}

#else

bool ApiRouter::dispatchDiagnosticsAndMaintenanceRoutes(const char*, const ApiRequest&,
                                                        ApiResponse&) {
    return false;
}

#endif  // ENABLE_EXTENDED_DIAGNOSTICS

}  // namespace api
}  // namespace tankview
