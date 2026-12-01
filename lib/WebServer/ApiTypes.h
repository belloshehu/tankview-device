#ifndef TANKVIEW_API_TYPES_H
#define TANKVIEW_API_TYPES_H

#include <stddef.h>
#include <stdint.h>

#include "AuthTypes.h"
#include "HalTypes.h"
#include "SensorTypes.h"
#include "app_config.h"

namespace tankview {
namespace api {

enum class HttpMethod : uint8_t {
    HTTP_M_UNKNOWN = 0,
    HTTP_M_GET,
    HTTP_M_POST,
    HTTP_M_PUT,
    HTTP_M_PATCH,
    HTTP_M_DELETE,
    HTTP_M_OPTIONS
};

inline const char* httpMethodToStr(HttpMethod m) {
    switch (m) {
        case HttpMethod::HTTP_M_GET:
            return "GET";
        case HttpMethod::HTTP_M_POST:
            return "POST";
        case HttpMethod::HTTP_M_PUT:
            return "PUT";
        case HttpMethod::HTTP_M_PATCH:
            return "PATCH";
        case HttpMethod::HTTP_M_DELETE:
            return "DELETE";
        case HttpMethod::HTTP_M_OPTIONS:
            return "OPTIONS";
        default:
            return "UNKNOWN";
    }
}

struct ApiRequest {
    HttpMethod                method;
    char                      uri[app_config::HTTP_MAX_URI_LENGTH + 1U];
    char                      path[128];
    char                      query[96];
    char                      contentType[64];
    const char*               body;
    size_t                    bodyLen;
    bool                      payloadTooLarge;
    security::RequestIdentity identity;
};

struct ApiResponse {
    uint16_t    httpStatus;
    const char* contentType;
    char*       bodyBuf;
    size_t      bodyCap;
    size_t      bodyLen;
    uint32_t    retryAfterSec;
    bool        corsEchoOrigin;
    char        allowedOrigin[96];
    char        setCookieHeader[160];
};

// Bounded, time-limited sensor calibration session (Phase 9 Section 15).
// Preserves previous valid calibration until validated commit succeeds!
struct CalibrationSession {
    bool                active;
    sensors::SensorType sensorType;
    hal::TimeMs         startedAtMs;
    hal::TimeMs         expiresAtMs;
    uint8_t             sampleCount;
    float               samplesRaw[4];
    float               samplesRef[4];
};

}  // namespace api
}  // namespace tankview

#endif  // TANKVIEW_API_TYPES_H
