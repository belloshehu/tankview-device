#include "ApiResponse.h"

#include <stdlib.h>
#include <string.h>

#include "version.h"

namespace tankview {
namespace api {

void ApiResponseHelper::writeError(ApiResponse& resp, uint16_t status, const char* code,
                                   const char* message, const char* reqId,
                                   const char* detailReason) {
    resp.httpStatus  = status;
    resp.contentType = "application/json; charset=utf-8";
    JsonWriter w(resp.bodyBuf, resp.bodyCap);
    w.beginObject();
    w.keyBool("success", false);
    w.key("error");
    w.beginObject();
    w.keyString("code", code != nullptr ? code : "INTERNAL_ERROR");
    w.keyString("message", message != nullptr ? message : "Request failed");
    if (detailReason != nullptr && detailReason[0] != '\0') {
        w.key("details");
        w.beginObject();
        w.keyString("reason", detailReason);
        w.endObject();
    }
    w.endObject();
    w.key("meta");
    w.beginObject();
    w.keyString("apiVersion", API_VERSION_STR);
    w.keyString("requestId", (reqId != nullptr && reqId[0] != '\0') ? reqId : "req-0");
    w.endObject();
    w.endObject();
    resp.bodyLen = w.length();
}

void ApiResponseHelper::beginSuccess(JsonWriter& w) {
    w.beginObject();
    w.keyBool("success", true);
    w.key("data");
}

void ApiResponseHelper::endSuccess(JsonWriter& w, ApiResponse& resp, uint16_t status,
                                   const char* reqId, uint32_t configRevision) {
    w.key("meta");
    w.beginObject();
    w.keyString("apiVersion", API_VERSION_STR);
    w.keyString("requestId", (reqId != nullptr && reqId[0] != '\0') ? reqId : "req-0");
    if (configRevision > 0U) {
        w.keyUInt("configurationRevision", configRevision);
    }
    w.endObject();
    w.endObject();

    if (w.overflowed()) {
        writeError(resp, 500U, "SERIALIZATION_OVERFLOW", "Response buffer capacity exceeded",
                   reqId);
        return;
    }
    resp.httpStatus  = status;
    resp.contentType = "application/json; charset=utf-8";
    resp.bodyLen     = w.length();
}

bool ApiResponseHelper::getQueryString(const char* query, const char* key, char* outVal,
                                       size_t maxLen) {
    if (query == nullptr || key == nullptr || outVal == nullptr || maxLen == 0U) {
        return false;
    }
    const size_t keyLen = strlen(key);
    const char* p       = query;
    while (*p != '\0') {
        if (strncmp(p, key, keyLen) == 0 && p[keyLen] == '=') {
            const char* valStart = p + keyLen + 1U;
            const char* amp      = strchr(valStart, '&');
            const size_t n       = (amp != nullptr) ? static_cast<size_t>(amp - valStart)
                                                    : strlen(valStart);
            const size_t cp      = (n < maxLen - 1U) ? n : (maxLen - 1U);
            memcpy(outVal, valStart, cp);
            outVal[cp] = '\0';
            return true;
        }
        const char* next = strchr(p, '&');
        if (next == nullptr) {
            break;
        }
        p = next + 1U;
    }
    return false;
}

bool ApiResponseHelper::getQueryUInt(const char* query, const char* key, uint32_t& outVal) {
    char tmp[24];
    if (!getQueryString(query, key, tmp, sizeof(tmp)) || tmp[0] == '\0') {
        return false;
    }
    if (tmp[0] == '-') {
        return false;
    }
    char* endPtr             = nullptr;
    const unsigned long val  = strtoul(tmp, &endPtr, 10);
    if (endPtr == tmp || *endPtr != '\0') {
        return false;
    }
    outVal = static_cast<uint32_t>(val);
    return true;
}

const char* ApiResponseHelper::sensorTypeToApiStr(sensors::SensorType t) {
    switch (t) {
        case sensors::SensorType::NONE:
            return "NONE";
        case sensors::SensorType::FLOAT_SWITCH:
            return "FLOAT_SWITCH";
        case sensors::SensorType::RESISTIVE_REED:
            return "RESISTIVE_REED";
        case sensors::SensorType::PRESSURE_HX710:
            return "PRESSURE_HX710";
        case sensors::SensorType::ULTRASONIC:
            return "ULTRASONIC";
        default:
            return "UNKNOWN";
    }
}

bool ApiResponseHelper::parseSensorType(const char* str, sensors::SensorType& outType) {
    if (str == nullptr) {
        return false;
    }
    if (strcmp(str, "NONE") == 0) {
        outType = sensors::SensorType::NONE;
        return true;
    }
    if (strcmp(str, "FLOAT_SWITCH") == 0) {
        outType = sensors::SensorType::FLOAT_SWITCH;
        return true;
    }
    if (strcmp(str, "RESISTIVE_REED") == 0) {
        outType = sensors::SensorType::RESISTIVE_REED;
        return true;
    }
    if (strcmp(str, "PRESSURE_HX710") == 0) {
        outType = sensors::SensorType::PRESSURE_HX710;
        return true;
    }
    return false;
}

const char* ApiResponseHelper::sensorHealthToApiStr(sensors::SensorHealthState h) {
    switch (h) {
        case sensors::SensorHealthState::HEALTHY:
            return "HEALTHY";
        case sensors::SensorHealthState::DEGRADED:
            return "DEGRADED";
        case sensors::SensorHealthState::SUSPECT:
            return "SUSPECT";
        case sensors::SensorHealthState::FAULTY:
            return "FAULTY";
        case sensors::SensorHealthState::STALE:
            return "STALE";
        case sensors::SensorHealthState::CALIBRATION_REQUIRED:
            return "CALIBRATION_REQUIRED";
        case sensors::SensorHealthState::UNAVAILABLE:
            return "UNAVAILABLE";
        case sensors::SensorHealthState::UNCONFIGURED:
            return "UNCONFIGURED";
        case sensors::SensorHealthState::INITIALIZING:
        default:
            return "INITIALIZING";
    }
}

const char* ApiResponseHelper::calibrationStatusToApiStr(sensors::CalibrationStatus s) {
    switch (s) {
        case sensors::CalibrationStatus::CALIBRATED:
            return "CALIBRATED";
        case sensors::CalibrationStatus::UNCALIBRATED:
            return "UNCALIBRATED";
        case sensors::CalibrationStatus::INVALID_CALIBRATION:
            return "INVALID_CALIBRATION";
        case sensors::CalibrationStatus::UNCONFIGURED:
        default:
            return "UNCONFIGURED";
    }
}

const char* ApiResponseHelper::measurementSourceToApiStr(sensors::MeasurementSource s) {
    switch (s) {
        case sensors::MeasurementSource::MEASURED:
            return "MEASURED";
        case sensors::MeasurementSource::ESTIMATED:
            return "ESTIMATED";
        case sensors::MeasurementSource::SIMULATED:
            return "SIMULATED";
        case sensors::MeasurementSource::UNKNOWN:
        default:
            return "UNKNOWN";
    }
}

const char* ApiResponseHelper::pumpStateToApiStr(pump::PumpState s) {
    switch (s) {
        case pump::PumpState::INITIALIZING:
            return "INITIALIZING";
        case pump::PumpState::STATE_DISABLED:
            return "DISABLED";
        case pump::PumpState::IDLE:
            return "IDLE";
        case pump::PumpState::START_PENDING:
            return "START_PENDING";
        case pump::PumpState::RUNNING:
            return "RUNNING";
        case pump::PumpState::STOPPING:
            return "STOPPING";
        case pump::PumpState::COOLDOWN:
            return "COOLDOWN";
        case pump::PumpState::FAULT_LOCKOUT:
            return "FAULT_LOCKOUT";
        case pump::PumpState::CONFIGURATION_PENDING:
            return "CONFIGURATION_PENDING";
        default:
            return "UNKNOWN";
    }
}

const char* ApiResponseHelper::pumpModeToApiStr(pump::PumpMode m) {
    switch (m) {
        case pump::PumpMode::OFF:
            return "OFF";
        case pump::PumpMode::AUTOMATIC:
            return "AUTOMATIC";
        case pump::PumpMode::MANUAL:
            return "MANUAL";
        case pump::PumpMode::PREDICTIVE:
            return "PREDICTIVE";
        case pump::PumpMode::SERVICE:
            return "SERVICE";
        default:
            return "UNKNOWN";
    }
}

bool ApiResponseHelper::parsePumpMode(const char* str, pump::PumpMode& outMode) {
    if (str == nullptr) {
        return false;
    }
    if (strcmp(str, "OFF") == 0) {
        outMode = pump::PumpMode::OFF;
        return true;
    }
    if (strcmp(str, "AUTOMATIC") == 0) {
        outMode = pump::PumpMode::AUTOMATIC;
        return true;
    }
    if (strcmp(str, "MANUAL") == 0) {
        outMode = pump::PumpMode::MANUAL;
        return true;
    }
    if (strcmp(str, "PREDICTIVE") == 0) {
        outMode = pump::PumpMode::PREDICTIVE;
        return true;
    }
    if (strcmp(str, "SERVICE") == 0) {
        outMode = pump::PumpMode::SERVICE;
        return true;
    }
    return false;
}

const char* ApiResponseHelper::safetyStateToApiStr(safety::SafetyState s) {
    switch (s) {
        case safety::SafetyState::INITIALIZING:
            return "INITIALIZING";
        case safety::SafetyState::NORMAL:
            return "NORMAL";
        case safety::SafetyState::DEGRADED:
            return "DEGRADED";
        case safety::SafetyState::RESTRICTED:
            return "RESTRICTED";
        case safety::SafetyState::SHUTDOWN_REQUIRED:
            return "SHUTDOWN_REQUIRED";
        case safety::SafetyState::LOCKOUT:
            return "LOCKOUT";
        case safety::SafetyState::RECOVERY_PENDING:
            return "RECOVERY_PENDING";
        default:
            return "UNKNOWN";
    }
}

const char* ApiResponseHelper::safetyRejectionToApiStr(safety::SafetyRejectionReason r) {
    switch (r) {
        case safety::SafetyRejectionReason::NONE:
            return "NONE";
        case safety::SafetyRejectionReason::PRODUCTION_RELAY_PROHIBITED:
            return "PRODUCTION_RELAY_PROHIBITED";
        case safety::SafetyRejectionReason::INSTALLATION_NOT_VERIFIED:
            return "INSTALLATION_NOT_VERIFIED";
        case safety::SafetyRejectionReason::FAULT_LOCKOUT_ACTIVE:
            return "FAULT_LOCKOUT_ACTIVE";
        case safety::SafetyRejectionReason::EMERGENCY_STOP_ACTIVE:
            return "EMERGENCY_STOP_ACTIVE";
        case safety::SafetyRejectionReason::SENSOR_UNAVAILABLE:
            return "SENSOR_UNAVAILABLE";
        case safety::SafetyRejectionReason::SENSOR_STALE:
            return "SENSOR_STALE";
        case safety::SafetyRejectionReason::CALIBRATION_REQUIRED:
            return "CALIBRATION_REQUIRED";
        case safety::SafetyRejectionReason::CONFIGURATION_IN_PROGRESS:
            return "CONFIGURATION_IN_PROGRESS";
        case safety::SafetyRejectionReason::CRITICAL_SENSOR_DISAGREEMENT:
            return "CRITICAL_SENSOR_DISAGREEMENT";
        case safety::SafetyRejectionReason::MAX_RUNTIME_EXCEEDED:
            return "MAX_RUNTIME_EXCEEDED";
        case safety::SafetyRejectionReason::RESTART_DELAY_ACTIVE:
            return "RESTART_DELAY_ACTIVE";
        case safety::SafetyRejectionReason::SIMULATED_SOURCE_FORBIDDEN:
            return "SIMULATED_SOURCE_FORBIDDEN";
        case safety::SafetyRejectionReason::HARDWARE_INTERLOCK_UNVERIFIED:
            return "HARDWARE_INTERLOCK_UNVERIFIED";
        case safety::SafetyRejectionReason::INVALID_CONFIGURATION:
            return "INVALID_CONFIGURATION";
        default:
            return "SAFETY_DENIED";
    }
}

const char* ApiResponseHelper::timeValidityToApiStr(timesvc::TimeValidity v) {
    switch (v) {
        case timesvc::TimeValidity::VALID_SYNCED:
            return "SYNCHRONIZED";
        case timesvc::TimeValidity::UNAVAILABLE:
            return "UNAVAILABLE";
        case timesvc::TimeValidity::UNSYNCHRONIZED:
        default:
            return "UNSYNCHRONIZED";
    }
}

}  // namespace api
}  // namespace tankview
