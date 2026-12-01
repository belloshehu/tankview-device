#include "CsrfProtection.h"

#include <string.h>

namespace tankview {
namespace auth {

bool CsrfProtection::isOriginTrusted(const char* originOrReferer, const char* allowedHost) {
    if (originOrReferer == nullptr || originOrReferer[0] == '\0') {
        return false;  // Browser cookie mutations MUST present a verifiable local Origin
    }
    if (strcmp(originOrReferer, "*") == 0 || strcmp(originOrReferer, "null") == 0) {
        return false;
    }
    const char* host = nullptr;
    if (strncmp(originOrReferer, "https://", 8U) == 0) {
        host = originOrReferer + 8U;
    } else if (strncmp(originOrReferer, "http://", 7U) == 0) {
        host = originOrReferer + 7U;
    } else {
        return false;
    }
    if (allowedHost != nullptr && allowedHost[0] != '\0' &&
        strncmp(host, allowedHost, strlen(allowedHost)) == 0) {
        return true;
    }
    if (strncmp(host, "192.168.", 8U) == 0 || strncmp(host, "10.", 3U) == 0 ||
        strncmp(host, "127.0.0.1", 9U) == 0 || strncmp(host, "localhost", 9U) == 0 ||
        strstr(host, ".local") != nullptr) {
        return true;
    }
    return false;
}

CsrfValidationResult CsrfProtection::validateCookieMutation(const SessionManager& sessions,
                                                            const char* sessionId,
                                                            const char* suppliedCsrfToken,
                                                            const char* originHeader,
                                                            const char* allowedHost) {
    if (!isOriginTrusted(originHeader, allowedHost)) {
        return {false, "untrusted_origin"};
    }
    if (suppliedCsrfToken == nullptr || suppliedCsrfToken[0] == '\0') {
        return {false, "csrf_token_missing"};
    }
    if (!sessions.validateCsrfForSession(sessionId, suppliedCsrfToken)) {
        return {false, "csrf_token_mismatch"};
    }
    return {true, "ok"};
}

}  // namespace auth
}  // namespace tankview
