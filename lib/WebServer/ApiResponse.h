#ifndef TANKVIEW_API_RESPONSE_H
#define TANKVIEW_API_RESPONSE_H

#include <stddef.h>
#include <stdint.h>

#include "ApiTypes.h"
#include "JsonCodec.h"
#include "PumpTypes.h"
#include "SafetyAuthorizer.h"
#include "SafetyState.h"
#include "SensorTypes.h"
#include "TimeTypes.h"

namespace tankview {
namespace api {

class ApiResponseHelper {
public:
    static void writeError(ApiResponse& resp, uint16_t status, const char* code,
                           const char* message, const char* reqId,
                           const char* detailReason = nullptr);

    static void beginSuccess(JsonWriter& w);
    static void endSuccess(JsonWriter& w, ApiResponse& resp, uint16_t status, const char* reqId,
                           uint32_t configRevision = 0U);

    // Query parameter parsers (zero-heap)
    static bool getQueryString(const char* query, const char* key, char* outVal, size_t maxLen);
    static bool getQueryUInt(const char* query, const char* key, uint32_t& outVal);

    // Safe canonical string converters (no raw enum integers leaked in API!)
    static const char* sensorTypeToApiStr(sensors::SensorType t);
    static bool parseSensorType(const char* str, sensors::SensorType& outType);
    static const char* sensorHealthToApiStr(sensors::SensorHealthState h);
    static const char* calibrationStatusToApiStr(sensors::CalibrationStatus s);
    static const char* measurementSourceToApiStr(sensors::MeasurementSource s);
    static const char* pumpStateToApiStr(pump::PumpState s);
    static const char* pumpModeToApiStr(pump::PumpMode m);
    static bool parsePumpMode(const char* str, pump::PumpMode& outMode);
    static const char* safetyStateToApiStr(safety::SafetyState s);
    static const char* safetyRejectionToApiStr(safety::SafetyRejectionReason r);
    static const char* timeValidityToApiStr(timesvc::TimeValidity v);
};

}  // namespace api
}  // namespace tankview

#endif  // TANKVIEW_API_RESPONSE_H
