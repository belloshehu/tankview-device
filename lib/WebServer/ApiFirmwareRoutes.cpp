#include "ApiRouter.h"
#include "feature_config.h"

#if !ENABLE_WEB_READONLY_MONITOR
#include <stdio.h>
#include <string.h>

#include "ApiResponse.h"
#include "AuthenticationManager.h"
#include "AuthorizationManager.h"
#include "DeviceIdentity.h"
#include "FactoryResetManager.h"
#include "FirmwareManifestValidator.h"
#include "FirmwareUpdateManager.h"
#include "JsonCodec.h"
#include "RateLimiter.h"
#include "SecurityMiddleware.h"
#include "TransportSecurityManager.h"
#include "feature_config.h"
#include "version.h"

namespace tankview {
namespace api {

namespace {

bool parseResetScope(const char* s, storage::FactoryResetScope& outScope) {
    if (s == nullptr) return false;
    if (strcmp(s, "NETWORK_ONLY") == 0) {
        outScope = storage::FactoryResetScope::RESET_NETWORK;
        return true;
    }
    if (strcmp(s, "AUTH_RECOVERY") == 0) {
        outScope = storage::FactoryResetScope::RESET_AUTH_RECOVERY;
        return true;
    }
    if (strcmp(s, "CONFIG_ONLY") == 0) {
        outScope = storage::FactoryResetScope::RESET_CONFIG;
        return true;
    }
    if (strcmp(s, "HISTORICAL_DATA") == 0) {
        outScope = storage::FactoryResetScope::RESET_HISTORICAL_DATA;
        return true;
    }
    if (strcmp(s, "OWNERSHIP_RESET") == 0) {
        outScope = storage::FactoryResetScope::RESET_OWNERSHIP;
        return true;
    }
    if (strcmp(s, "FULL_FACTORY_RESET") == 0) {
        outScope = storage::FactoryResetScope::RESET_FULL_FACTORY;
        return true;
    }
    return false;
}

}  // namespace

bool ApiRouter::dispatchFirmwareAndSecurityRoutes(const char* sub, const ApiRequest& req,
                                                  ApiResponse& resp) {
    const char* reqId = req.identity.requestId;
    security::AuthContext auth{};

    // GET /api/v1/firmware/status
    if (strcmp(sub, "/firmware/status") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return true;
        }
        if (!ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED,
                               false, ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            return true;
        }
        JsonWriter w(resp.bodyBuf, resp.bodyCap);
        ApiResponseHelper::beginSuccess(w);
        w.beginObject();
        w.keyString("firmwareVersion", FW_VERSION_STRING);
        w.keyString("buildId", FW_BUILD_ID);
        w.keyString("gitCommit", FW_GIT_COMMIT);
        w.keyString("releaseChannel", FW_RELEASE_CHANNEL);
        w.keyString("hardwareRevision",
                    deps_.identity != nullptr ? deps_.identity->getInfo().hardwareRevision
                                              : FW_HW_REV_COMPAT);
        w.keyUInt("securityVersion", FW_SECURITY_VERSION);
        w.keyUInt("configSchemaVersion", FW_CONFIG_SCHEMA_VERSION);
        w.keyUInt("storageSchemaVersion", FW_STORAGE_SCHEMA_VERSION);
        w.keyUInt("bleProtocolVersion", FW_BLE_PROTOCOL_VERSION);
        if (deps_.firmwareUpdate != nullptr) {
            const ota::FirmwareUpdateStatus st = deps_.firmwareUpdate->getStatus();
            w.keyString("state", ota::otaStateToStr(st.state));
            w.keyString("lastError", ota::otaErrorToStr(st.lastError));
            w.keyBool("dualSlotSupported", st.dualSlotSupported);
            w.keyBool("rollbackSupported", st.rollbackSupported);
            w.keyBool("signedVerificationEnabled", st.signedVerificationEnabled);
            w.keyBool("signingKeyConfigured", st.signingKeyConfigured);
            w.keyBool("pendingBootVerify", st.pendingBootVerify);
            w.keyBool("recoveryActive", st.recoveryActive);
            w.keyString("recoveryReason", ota::recoveryReasonToStr(st.recoveryReason));
            w.keyString("runningSlot", st.runningSlot);
            w.keyString("targetSlot", st.targetSlot);
            w.keyUInt("slotCapacityBytes", st.slotCapacityBytes);
            w.keyUInt("minSecurityVersionFloor", st.minSecurityVersionFloor);
            w.keyUInt("bytesReceived", st.bytesReceived);
            w.keyUInt("totalBytes", st.totalBytes);
            w.keyUInt("progressPercent", st.progressPercent);
            w.keyBool("cancellable", st.cancellable);
            w.keyString("targetVersion", st.targetVersion);
            w.keyString("lastResultMessage", st.lastResultMessage);
        } else {
            w.keyString("state", "UNAVAILABLE");
            w.keyBool("dualSlotSupported", false);
            w.keyBool("rollbackSupported", false);
        }
        w.endObject();
        ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
        return true;
    }

    // POST /api/v1/firmware/begin
    if (strcmp(sub, "/firmware/begin") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return true;
        }
        if (!ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR, true,
                               ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            return true;
        }
        if (deps_.firmwareUpdate == nullptr) {
            ApiResponseHelper::writeError(resp, 503U, "OTA_UNAVAILABLE",
                                          "Firmware update subsystem unavailable", reqId);
            return true;
        }
        if (!validateJsonBody(req, resp, reqId)) {
            return true;
        }
        ota::FirmwareReleaseManifest manifest{};
        if (!ota::FirmwareManifestValidator::parseManifestJson(req.body, req.bodyLen, manifest)) {
            ApiResponseHelper::writeError(resp, 400U, "OTA_MANIFEST_INVALID",
                                          "Release manifest JSON missing required fields", reqId);
            return true;
        }
        char physCode[16] = {0};
        (void)JsonParser::getString(req.body, req.bodyLen, "physicalChallenge", physCode,
                                    sizeof(physCode));

        const ota::FirmwareOpResult r = deps_.firmwareUpdate->beginLocalUpdate(
            manifest, physCode, auth.userId, "rest", false);
        if (!r.ok) {
            const uint16_t code =
                (r.error == ota::FirmwareUpdateError::ERR_PHYSICAL_AUTH_REQUIRED)
                    ? 403U
                    : (r.error == ota::FirmwareUpdateError::ERR_INSUFFICIENT_HEAP ||
                       r.error == ota::FirmwareUpdateError::ERR_PUMP_NOT_SAFE_OFF)
                          ? 409U
                          : (r.error == ota::FirmwareUpdateError::ERR_IMAGE_TOO_LARGE) ? 413U
                                                                                       : 400U;
            ApiResponseHelper::writeError(resp, code, ota::otaErrorToStr(r.error), r.detail, reqId);
            return true;
        }
        JsonWriter w(resp.bodyBuf, resp.bodyCap);
        ApiResponseHelper::beginSuccess(w);
        w.beginObject();
        w.keyString("state", ota::otaStateToStr(r.state));
        w.keyString("detail", r.detail);
        w.endObject();
        ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
        return true;
    }

    // POST /api/v1/firmware/cancel
    if (strcmp(sub, "/firmware/cancel") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return true;
        }
        if (!ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR, true,
                               ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            return true;
        }
        if (deps_.firmwareUpdate == nullptr) {
            ApiResponseHelper::writeError(resp, 503U, "OTA_UNAVAILABLE", "Unavailable", reqId);
            return true;
        }
        const ota::FirmwareOpResult r = deps_.firmwareUpdate->cancelUpdate("cancelled_by_admin");
        if (!r.ok) {
            ApiResponseHelper::writeError(resp, 409U, ota::otaErrorToStr(r.error), r.detail, reqId);
            return true;
        }
        JsonWriter w(resp.bodyBuf, resp.bodyCap);
        ApiResponseHelper::beginSuccess(w);
        w.beginObject();
        w.keyString("state", ota::otaStateToStr(r.state));
        w.keyString("detail", r.detail);
        w.endObject();
        ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
        return true;
    }

    // POST /api/v1/firmware/reboot
    if (strcmp(sub, "/firmware/reboot") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return true;
        }
        if (!ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR, true,
                               ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            return true;
        }
        if (deps_.firmwareUpdate == nullptr) {
            ApiResponseHelper::writeError(resp, 503U, "OTA_UNAVAILABLE", "Unavailable", reqId);
            return true;
        }
        const ota::FirmwareOpResult r =
            deps_.firmwareUpdate->commitAndReboot(auth.userId, "rest");
        if (!r.ok) {
            ApiResponseHelper::writeError(resp, 409U, ota::otaErrorToStr(r.error), r.detail, reqId);
            return true;
        }
        JsonWriter w(resp.bodyBuf, resp.bodyCap);
        ApiResponseHelper::beginSuccess(w);
        w.beginObject();
        w.keyString("state", ota::otaStateToStr(r.state));
        w.keyString("detail", r.detail);
        w.endObject();
        ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
        return true;
    }

    // POST /api/v1/firmware/rollback
    if (strcmp(sub, "/firmware/rollback") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return true;
        }
        if (!ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR, true,
                               ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            return true;
        }
        if (deps_.firmwareUpdate == nullptr) {
            ApiResponseHelper::writeError(resp, 503U, "OTA_UNAVAILABLE", "Unavailable", reqId);
            return true;
        }
        const ota::FirmwareOpResult r =
            deps_.firmwareUpdate->triggerAuthorizedRollback(auth.userId, "rest");
        if (!r.ok) {
            ApiResponseHelper::writeError(resp, 409U, ota::otaErrorToStr(r.error), r.detail, reqId);
            return true;
        }
        JsonWriter w(resp.bodyBuf, resp.bodyCap);
        ApiResponseHelper::beginSuccess(w);
        w.beginObject();
        w.keyString("state", ota::otaStateToStr(r.state));
        w.keyString("detail", r.detail);
        w.endObject();
        ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
        return true;
    }

    // POST /api/v1/system/factory-reset
    if (strcmp(sub, "/system/factory-reset") == 0) {
        if (req.method != HttpMethod::HTTP_M_POST) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use POST", reqId);
            return true;
        }
        if (!ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_ADMINISTRATOR, true,
                               ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            return true;
        }
        if (deps_.factoryReset == nullptr) {
            ApiResponseHelper::writeError(resp, 503U, "RESET_UNAVAILABLE", "Unavailable", reqId);
            return true;
        }
        if (!validateJsonBody(req, resp, reqId)) {
            return true;
        }
        char scopeStr[24] = {0};
        char physCode[16] = {0};
        storage::FactoryResetScope scope = storage::FactoryResetScope::RESET_NETWORK;
        if (JsonParser::getString(req.body, req.bodyLen, "scope", scopeStr, sizeof(scopeStr)) !=
                JsonParser::ParseStatus::JSON_OK ||
            !parseResetScope(scopeStr, scope)) {
            ApiResponseHelper::writeError(resp, 400U, "INVALID_RESET_SCOPE",
                                          "Valid scope required", reqId);
            return true;
        }
        (void)JsonParser::getString(req.body, req.bodyLen, "physicalChallenge", physCode,
                                    sizeof(physCode));
        const storage::FactoryResetResult r =
            deps_.factoryReset->executeReset(scope, physCode, false, auth.userId, "rest");
        if (!r.ok) {
            const uint16_t code =
                (r.status == storage::FactoryResetStatus::FR_PHYSICAL_AUTH_REQUIRED) ? 403U : 409U;
            ApiResponseHelper::writeError(resp, code, "FACTORY_RESET_REJECTED", r.detail, reqId);
            return true;
        }
        JsonWriter w(resp.bodyBuf, resp.bodyCap);
        ApiResponseHelper::beginSuccess(w);
        w.beginObject();
        w.keyString("scope", storage::factoryResetScopeToStr(r.scope));
        w.keyBool("safetyLockoutPreserved", r.safetyLockoutPreserved);
        w.keyBool("manufacturingIdentityPreserved", r.manufacturingIdentityPreserved);
        w.keyBool("floatSwitchRestored", r.floatSwitchRestored);
        w.keyBool("rebootRecommended", r.rebootRecommended);
        w.keyString("detail", r.detail);
        w.endObject();
        ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
        return true;
    }

    // GET /api/v1/security/status (Honest hardware & software security posture)
    if (strcmp(sub, "/security/status") == 0) {
        if (req.method != HttpMethod::HTTP_M_GET) {
            ApiResponseHelper::writeError(resp, 405U, "METHOD_NOT_ALLOWED", "Use GET", reqId);
            return true;
        }
        if (!ensureAuthAndRate(req, resp, security::EndpointAccessLevel::ACCESS_AUTHENTICATED,
                               false, ratelimit::RateLimitCategory::RL_HTTP_GENERAL, auth)) {
            return true;
        }
        JsonWriter w(resp.bodyBuf, resp.bodyCap);
        ApiResponseHelper::beginSuccess(w);
        w.beginObject();
        if (deps_.authManager != nullptr) {
            const auto ts = deps_.authManager->getTransportSecurity().getStatus();
            w.keyString("transportMode", auth::transportModeToStr(ts.mode));
            w.keyBool("tlsActive", ts.mode == auth::TransportSecurityMode::TRANS_TLS_ACTIVE);
            w.keyBool("perDeviceCertProvisioned", ts.perDeviceCertProvisioned);
            w.keyString("certFingerprintSha256", ts.certFingerprintSha256);
            w.keyBool("secureBootEnabled", ts.secureBootEnabled);
            w.keyBool("flashEncryptionEnabled", ts.flashEncryptionEnabled);
            w.keyBool("nvsEncryptionEnabled", ts.nvsEncryptionEnabled);
            w.keyUInt("maxConcurrentTlsSockets", ts.maxConcurrentTlsSockets);
            w.keyUInt("estimatedHeapPerTlsSocketBytes", ts.estimatedHeapPerTlsSocketBytes);
        }
        w.keyBool("signedOtaVerificationEnabled", ENABLE_OTA != 0);
        w.keyBool("efuseAntiRollbackEnabled", false);
        w.keyBool("softwareDowngradeProtectionEnabled", true);
        w.keyString("releaseChannel", FW_RELEASE_CHANNEL);
        w.keyBool("productionBuild", TANKVIEW_PROD_BUILD != 0);
        w.endObject();
        ApiResponseHelper::endSuccess(w, resp, 200U, reqId, getCurrentConfigRevision());
        return true;
    }

    return false;
}

bool ApiRouter::handleStreamingFirmwareChunk(const security::RequestIdentity& id, size_t totalBytes,
                                             const uint8_t* chunk, size_t chunkLen, bool isFirst,
                                             bool isLast, uint16_t& outHttpStatus, char* outJson,
                                             size_t outJsonCap) {
    if (isFirst) {
        // Strictly verify admin auth + RBAC + CSRF + TLS on first chunk before touching flash!
        ApiRequest fakeReq{};
        fakeReq.method   = HttpMethod::HTTP_M_POST;
        strncpy(fakeReq.path, "/api/v1/firmware/upload", sizeof(fakeReq.path) - 1U);
        fakeReq.identity = id;

        ApiResponse fakeResp{};
        fakeResp.bodyBuf = outJson;
        fakeResp.bodyCap = outJsonCap;
        security::AuthContext auth{};
        if (!ensureAuthAndRate(fakeReq, fakeResp,
                               security::EndpointAccessLevel::ACCESS_ADMINISTRATOR, true,
                               ratelimit::RateLimitCategory::RL_CONFIG_MUTATION, auth)) {
            outHttpStatus = fakeResp.httpStatus;
            return false;
        }
        if (deps_.firmwareUpdate == nullptr) {
            outHttpStatus = 503U;
            snprintf(outJson, outJsonCap,
                     "{\"ok\":false,\"error\":{\"code\":\"OTA_UNAVAILABLE\"}}");
            return false;
        }
        if (totalBytes == 0U || totalBytes > app_config::OTA_APP_SLOT_CAPACITY_BYTES) {
            outHttpStatus = 413U;
            snprintf(outJson, outJsonCap,
                     "{\"ok\":false,\"error\":{\"code\":\"ERR_IMAGE_TOO_LARGE\"}}");
            return false;
        }
    }

    if (chunk == nullptr || chunkLen == 0U) {
        if (deps_.firmwareUpdate != nullptr) {
            (void)deps_.firmwareUpdate->cancelUpdate("stream_interrupted");
        }
        outHttpStatus = 408U;
        return false;
    }

    const ota::FirmwareOpResult wr = deps_.firmwareUpdate->writeChunk(chunk, chunkLen);
    if (!wr.ok) {
        outHttpStatus = 400U;
        snprintf(outJson, outJsonCap,
                 "{\"ok\":false,\"error\":{\"code\":\"%s\",\"message\":\"%s\"}}",
                 ota::otaErrorToStr(wr.error), wr.detail);
        return false;
    }

    if (isLast) {
        const ota::FirmwareOpResult fin = deps_.firmwareUpdate->finishAndVerify(0UL, "rest");
        if (!fin.ok) {
            outHttpStatus = 400U;
            snprintf(outJson, outJsonCap,
                     "{\"ok\":false,\"error\":{\"code\":\"%s\",\"message\":\"%s\"}}",
                     ota::otaErrorToStr(fin.error), fin.detail);
            return false;
        }
        outHttpStatus = 200U;
        snprintf(outJson, outJsonCap,
                 "{\"ok\":true,\"data\":{\"state\":\"%s\",\"detail\":\"%s\"}}",
                 ota::otaStateToStr(fin.state), fin.detail);
    } else {
        outHttpStatus = 200U;
    }
    return true;
}

}  // namespace api
}  // namespace tankview

#else
namespace tankview {
namespace api {
bool ApiRouter::dispatchFirmwareAndSecurityRoutes(const char*, const ApiRequest&, ApiResponse&) {
    return false;
}
bool ApiRouter::handleStreamingFirmwareChunk(const security::RequestIdentity&, size_t,
                                             const uint8_t*, size_t, bool, bool,
                                             uint16_t& outHttpStatus, char* outJson,
                                             size_t outJsonCap) {
    outHttpStatus = 405U;
    if (outJson != nullptr && outJsonCap > 0U) {
        outJson[0] = '\0';
    }
    return false;
}
}  // namespace api
}  // namespace tankview
#endif
