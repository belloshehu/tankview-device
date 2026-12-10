#include "PasswordPolicy.h"

#include <ctype.h>
#include <string.h>

namespace tankview {
namespace auth {

namespace {

bool containsCaseInsensitive(const char* hay, size_t hayLen, const char* needle) {
    if (hay == nullptr || needle == nullptr || needle[0] == '\0') {
        return false;
    }
    const size_t nLen = strlen(needle);
    if (nLen > hayLen) {
        return false;
    }
    for (size_t i = 0U; i + nLen <= hayLen; ++i) {
        size_t j = 0U;
        while (j < nLen && tolower(static_cast<unsigned char>(hay[i + j])) ==
                               tolower(static_cast<unsigned char>(needle[j]))) {
            ++j;
        }
        if (j == nLen) {
            return true;
        }
    }
    return false;
}

bool equalsCaseInsensitive(const char* a, size_t aLen, const char* b) {
    if (a == nullptr || b == nullptr) {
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

}  // namespace

bool PasswordPolicy::validateUsername(const char* username) {
    if (username == nullptr) {
        return false;
    }
    const size_t len = strnlen(username, 32U);
    if (len < 3U || len > 23U) {
        return false;
    }
    for (size_t i = 0U; i < len; ++i) {
        const unsigned char c = static_cast<unsigned char>(username[i]);
        const bool ok = (isalnum(c) != 0) || c == '_' || c == '-' || c == '.';
        if (!ok) {
            return false;
        }
    }
    return true;
}

PasswordPolicyError PasswordPolicy::validate(const char* password, size_t len, const char* username,
                                             const char* deviceId,
                                             const PasswordPolicyConfig& cfg) {
    if (password == nullptr || len < cfg.minLength) {
        return PasswordPolicyError::PWD_TOO_SHORT;
    }
    if (len > cfg.maxLength) {
        return PasswordPolicyError::PWD_TOO_LONG;  // Never silently truncate!
    }

    // Printable UTF-8 / ASCII characters allowed; reject ASCII control chars (< 0x20 or 0x7F)
    bool allSame = true;
    for (size_t i = 0U; i < len; ++i) {
        const unsigned char c = static_cast<unsigned char>(password[i]);
        if (c < 0x20U || c == 0x7FU) {
            return PasswordPolicyError::PWD_INVALID_CHAR;
        }
        if (i > 0U && password[i] != password[0]) {
            allSame = false;
        }
    }
    if (allSame) {
        return PasswordPolicyError::PWD_WEAK_COMMON;
    }

    // Bounded list of known defaults / common weak passwords
    static const char* const kCommonWeak[] = {
        "admin",              "password",          "12345678",         "123456789",
        "1234567890",         "tankview",          "qwerty12",         "qwertyui",
        "letmein1",           "changeme",          "pass1234",         "00000000",
        "password1234567",    "password12345678",  "123456789012345",  "1234567890123456",
        "tankview1234567",    "tankview12345678",  "tankview2026admin", "tankviewdefault",
        "adminadminadmin",    "qwertyuiopasdfg",   "sightekdefaultpwd", "changemepassword",
        "letmeinletmein1",    "administrator123"};
    for (size_t i = 0U; i < (sizeof(kCommonWeak) / sizeof(kCommonWeak[0])); ++i) {
        if (equalsCaseInsensitive(password, len, kCommonWeak[i])) {
            return PasswordPolicyError::PWD_WEAK_COMMON;
        }
    }

    if (deviceId != nullptr && strlen(deviceId) >= 5U &&
        containsCaseInsensitive(password, len, deviceId)) {
        return PasswordPolicyError::PWD_CONTAINS_DEVICE_ID;
    }

    if (username != nullptr && strlen(username) >= 3U &&
        containsCaseInsensitive(password, len, username)) {
        return PasswordPolicyError::PWD_CONTAINS_USERNAME;
    }

    return PasswordPolicyError::PWD_OK;
}

}  // namespace auth
}  // namespace tankview
