#include "CsrfProtection.h"

#include <ctype.h>
#include <string.h>

namespace tankview {
namespace auth {

namespace {

bool equalsIgnoreCase(const char* a, size_t aLen, const char* b) {
    if (b == nullptr) {
        return false;
    }
    const size_t bLen = strlen(b);
    if (aLen != bLen) {
        return false;
    }
    for (size_t i = 0U; i < aLen; ++i) {
        if (tolower(static_cast<unsigned char>(a[i])) !=
            tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

bool isValidPrivateIpv4(const char* host, size_t len) {
    if (len < 7U || len > 15U) {
        return false;
    }
    uint16_t octets[4] = {0, 0, 0, 0};
    size_t   octetIdx  = 0U;
    size_t   digits    = 0U;
    for (size_t i = 0U; i < len; ++i) {
        const char c = host[i];
        if (c == '.') {
            if (digits == 0U || octetIdx >= 3U) {
                return false;
            }
            ++octetIdx;
            digits = 0U;
        } else if (c >= '0' && c <= '9') {
            octets[octetIdx] = static_cast<uint16_t>(octets[octetIdx] * 10U + (c - '0'));
            if (octets[octetIdx] > 255U || ++digits > 3U) {
                return false;
            }
        } else {
            return false;
        }
    }
    if (octetIdx != 3U || digits == 0U) {
        return false;
    }
    // Loopback 127.0.0.1, RFC-1918 192.168.0.0/16, 10.0.0.0/8, 172.16.0.0/12
    if (octets[0] == 127U && octets[1] == 0U && octets[2] == 0U && octets[3] == 1U) {
        return true;
    }
    if (octets[0] == 192U && octets[1] == 168U) {
        return true;
    }
    if (octets[0] == 10U) {
        return true;
    }
    if (octets[0] == 172U && octets[1] >= 16U && octets[1] <= 31U) {
        return true;
    }
    return false;
}

bool isValidSingleLabelMdnsLocal(const char* host, size_t len) {
    // Must strictly end with ".local" and contain no other dots (blocks evil.local.attacker.com)
    if (len < 7U || len > 63U) {
        return false;
    }
    if (!equalsIgnoreCase(host + (len - 6U), 6U, ".local")) {
        return false;
    }
    const size_t labelLen = len - 6U;
    if (labelLen == 0U || host[0] == '-' || host[labelLen - 1U] == '-') {
        return false;
    }
    for (size_t i = 0U; i < labelLen; ++i) {
        const unsigned char c = static_cast<unsigned char>(host[i]);
        if (!isalnum(c) && c != '-') {
            return false;
        }
    }
    return true;
}

}  // namespace

bool CsrfProtection::isOriginTrusted(const char* originOrReferer, const char* allowedHost,
                                     bool requireHttps, const char* activeDeviceIp) {
    if (originOrReferer == nullptr || originOrReferer[0] == '\0') {
        return false;  // Browser cookie mutations MUST present a verifiable local Origin
    }
    if (strcmp(originOrReferer, "*") == 0 || strcmp(originOrReferer, "null") == 0) {
        return false;
    }

    const char* host    = nullptr;
    bool        isHttps = false;
    if (strncmp(originOrReferer, "https://", 8U) == 0) {
        host    = originOrReferer + 8U;
        isHttps = true;
    } else if (strncmp(originOrReferer, "http://", 7U) == 0) {
        host    = originOrReferer + 7U;
        isHttps = false;
    } else {
        return false;
    }

    if (requireHttps && !isHttps) {
        return false;
    }

    // Extract exact host authority (stop at port ':', path '/', or NUL; reject userinfo '@', '\\', whitespace)
    size_t hostLen = 0U;
    while (host[hostLen] != '\0' && host[hostLen] != ':' && host[hostLen] != '/') {
        const unsigned char c = static_cast<unsigned char>(host[hostLen]);
        if (c == '@' || c == '\\' || c <= 0x20U) {
            return false;
        }
        ++hostLen;
    }
    if (hostLen == 0U || hostLen > 63U) {
        return false;
    }

    // If port is present, verify digits only (blocks "localhost:80@evil.com")
    if (host[hostLen] == ':') {
        size_t p = hostLen + 1U;
        size_t pDigits = 0U;
        while (host[p] != '\0' && host[p] != '/') {
            if (host[p] < '0' || host[p] > '9' || ++pDigits > 5U) {
                return false;
            }
            ++p;
        }
        if (pDigits == 0U) {
            return false;
        }
    }

    // 1. Exact match against configured device hostname or "<allowedHost>.local"
    if (allowedHost != nullptr && allowedHost[0] != '\0') {
        if (equalsIgnoreCase(host, hostLen, allowedHost)) {
            return true;
        }
        const size_t ahLen = strlen(allowedHost);
        if (hostLen == ahLen + 6U &&
            equalsIgnoreCase(host, ahLen, allowedHost) &&
            equalsIgnoreCase(host + ahLen, 6U, ".local")) {
            return true;
        }
    }

    // 2. Exact match against active device IP (if supplied) or AP IP / localhost
    if (activeDeviceIp != nullptr && activeDeviceIp[0] != '\0' &&
        equalsIgnoreCase(host, hostLen, activeDeviceIp)) {
        return true;
    }
    if (equalsIgnoreCase(host, hostLen, "localhost") ||
        equalsIgnoreCase(host, hostLen, "192.168.4.1")) {
        return true;
    }

    // 3. Strictly validated private IPv4 literal or single-label ".local" mDNS hostname
    if (isValidPrivateIpv4(host, hostLen)) {
        return true;
    }
    if (isValidSingleLabelMdnsLocal(host, hostLen)) {
        return true;
    }

    return false;
}

CsrfValidationResult CsrfProtection::validateCookieMutation(const SessionManager& sessions,
                                                            const char* sessionId,
                                                            const char* suppliedCsrfToken,
                                                            const char* originHeader,
                                                            const char* allowedHost,
                                                            bool requireHttps,
                                                            const char* activeDeviceIp) {
    if (!isOriginTrusted(originHeader, allowedHost, requireHttps, activeDeviceIp)) {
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
