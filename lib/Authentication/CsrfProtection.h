#ifndef TANKVIEW_CSRF_PROTECTION_H
#define TANKVIEW_CSRF_PROTECTION_H

#include "ApiTypes.h"
#include "SessionManager.h"

namespace tankview {
namespace auth {

struct CsrfValidationResult {
    bool        valid;
    const char* reason;
};

// Session-bound CSRF + strict Origin/Referer protection for cookie-authenticated browser mutations.
// Phase 17 hardening: enforces host-end delimiter, rejects userinfo/subdomain spoofing,
// validates private IPv4 literals strictly, and optionally enforces HTTPS when TLS is active.
class CsrfProtection {
public:
    static bool isStateChangingMethod(api::HttpMethod m) {
        return m == api::HttpMethod::HTTP_M_POST || m == api::HttpMethod::HTTP_M_PUT ||
               m == api::HttpMethod::HTTP_M_PATCH || m == api::HttpMethod::HTTP_M_DELETE;
    }

    static bool isOriginTrusted(const char* originOrReferer, const char* allowedHost,
                                bool requireHttps = false, const char* activeDeviceIp = nullptr);

    static CsrfValidationResult validateCookieMutation(const SessionManager& sessions,
                                                       const char* sessionId,
                                                       const char* suppliedCsrfToken,
                                                       const char* originHeader,
                                                       const char* allowedHost,
                                                       bool requireHttps = false,
                                                       const char* activeDeviceIp = nullptr);
};

}  // namespace auth
}  // namespace tankview

#endif  // TANKVIEW_CSRF_PROTECTION_H
