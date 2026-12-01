#include "JsonCodec.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace tankview {
namespace api {

JsonWriter::JsonWriter(char* buffer, size_t capacity)
    : buf_(buffer),
      cap_(capacity),
      pos_(0U),
      overflow_(buffer == nullptr || capacity == 0U),
      expectingValueAfterKey_(false),
      depth_(0U) {
    memset(needComma_, 0, sizeof(needComma_));
    if (!overflow_) {
        buf_[0] = '\0';
    }
}

void JsonWriter::putChar(char c) {
    if (overflow_) {
        return;
    }
    if (pos_ + 1U >= cap_) {
        overflow_ = true;
        return;
    }
    buf_[pos_++] = c;
    buf_[pos_]   = '\0';
}

void JsonWriter::putRaw(const char* s) {
    if (overflow_ || s == nullptr) {
        return;
    }
    while (*s != '\0') {
        putChar(*s++);
    }
}

void JsonWriter::putEscapedString(const char* s) {
    putChar('"');
    if (s != nullptr) {
        while (*s != '\0') {
            const unsigned char c = static_cast<unsigned char>(*s++);
            switch (c) {
                case '"':
                    putRaw("\\\"");
                    break;
                case '\\':
                    putRaw("\\\\");
                    break;
                case '\b':
                    putRaw("\\b");
                    break;
                case '\f':
                    putRaw("\\f");
                    break;
                case '\n':
                    putRaw("\\n");
                    break;
                case '\r':
                    putRaw("\\r");
                    break;
                case '\t':
                    putRaw("\\t");
                    break;
                default:
                    if (c < 0x20U) {
                        char esc[8];
                        snprintf(esc, sizeof(esc), "\\u%04x", static_cast<unsigned>(c));
                        putRaw(esc);
                    } else {
                        putChar(static_cast<char>(c));
                    }
                    break;
            }
        }
    }
    putChar('"');
}

void JsonWriter::prepareValue() {
    if (expectingValueAfterKey_) {
        expectingValueAfterKey_ = false;
        return;
    }
    if (depth_ > 0U && needComma_[depth_ - 1U]) {
        putChar(',');
    }
    if (depth_ > 0U) {
        needComma_[depth_ - 1U] = true;
    }
}

void JsonWriter::beginObject() {
    prepareValue();
    putChar('{');
    if (depth_ < kMaxDepth) {
        needComma_[depth_++] = false;
    } else {
        overflow_ = true;
    }
}

void JsonWriter::endObject() {
    putChar('}');
    if (depth_ > 0U) {
        --depth_;
    }
}

void JsonWriter::beginArray() {
    prepareValue();
    putChar('[');
    if (depth_ < kMaxDepth) {
        needComma_[depth_++] = false;
    } else {
        overflow_ = true;
    }
}

void JsonWriter::endArray() {
    putChar(']');
    if (depth_ > 0U) {
        --depth_;
    }
}

void JsonWriter::key(const char* name) {
    if (depth_ > 0U && needComma_[depth_ - 1U]) {
        putChar(',');
    }
    if (depth_ > 0U) {
        needComma_[depth_ - 1U] = true;
    }
    putEscapedString(name);
    putChar(':');
    expectingValueAfterKey_ = true;
}

void JsonWriter::keyString(const char* name, const char* value) {
    key(name);
    if (value == nullptr) {
        valueNull();
    } else {
        valueString(value);
    }
}

void JsonWriter::keyBool(const char* name, bool value) {
    key(name);
    prepareValue();
    putRaw(value ? "true" : "false");
}

void JsonWriter::keyInt(const char* name, int32_t value) {
    key(name);
    prepareValue();
    char tmp[16];
    snprintf(tmp, sizeof(tmp), "%ld", static_cast<long>(value));
    putRaw(tmp);
}

void JsonWriter::keyUInt(const char* name, uint32_t value) {
    key(name);
    valueUInt(value);
}

void JsonWriter::keyUInt64(const char* name, uint64_t value) {
    key(name);
    prepareValue();
    char tmp[24];
    snprintf(tmp, sizeof(tmp), "%llu", static_cast<unsigned long long>(value));
    putRaw(tmp);
}

void JsonWriter::keyFloat(const char* name, float value, uint8_t decimals) {
    key(name);
    valueFloat(value, decimals);
}

void JsonWriter::keyOptionalFloat(const char* name, bool hasVal, float value, uint8_t decimals) {
    if (!hasVal || !isfinite(value)) {
        keyNull(name);
    } else {
        keyFloat(name, value, decimals);
    }
}

void JsonWriter::keyNull(const char* name) {
    key(name);
    valueNull();
}

void JsonWriter::keyRawJson(const char* name, const char* rawJson) {
    key(name);
    prepareValue();
    putRaw((rawJson != nullptr && rawJson[0] != '\0') ? rawJson : "null");
}

void JsonWriter::valueString(const char* value) {
    prepareValue();
    putEscapedString(value);
}

void JsonWriter::valueUInt(uint32_t value) {
    prepareValue();
    char tmp[16];
    snprintf(tmp, sizeof(tmp), "%lu", static_cast<unsigned long>(value));
    putRaw(tmp);
}

void JsonWriter::valueFloat(float value, uint8_t decimals) {
    prepareValue();
    if (!isfinite(value)) {
        putRaw("null");
        return;
    }
    char fmt[8];
    snprintf(fmt, sizeof(fmt), "%%.%uf", static_cast<unsigned>(decimals > 4U ? 4U : decimals));
    char tmp[24];
    snprintf(tmp, sizeof(tmp), fmt, static_cast<double>(value));
    putRaw(tmp);
}

void JsonWriter::valueNull() {
    prepareValue();
    putRaw("null");
}

// ============================================================================
// Strict RFC-8259 JsonParser
// ============================================================================

void JsonParser::skipWs(const char* s, size_t len, size_t& pos) {
    while (pos < len && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\r' || s[pos] == '\n')) {
        ++pos;
    }
}

JsonParser::ParseStatus JsonParser::skipString(const char* s, size_t len, size_t& pos) {
    if (pos >= len || s[pos] != '"') {
        return ParseStatus::JSON_MALFORMED;
    }
    ++pos;
    while (pos < len) {
        const unsigned char c = static_cast<unsigned char>(s[pos]);
        if (c < 0x20U) {
            return ParseStatus::JSON_MALFORMED;
        }
        if (c == '\\') {
            ++pos;
            if (pos >= len) {
                return ParseStatus::JSON_MALFORMED;
            }
            const char e = s[pos];
            if (e == '"' || e == '\\' || e == '/' || e == 'b' || e == 'f' || e == 'n' ||
                e == 'r' || e == 't') {
                ++pos;
            } else if (e == 'u') {
                if (pos + 4U >= len) {
                    return ParseStatus::JSON_MALFORMED;
                }
                for (size_t k = 1U; k <= 4U; ++k) {
                    if (!isxdigit(static_cast<unsigned char>(s[pos + k]))) {
                        return ParseStatus::JSON_MALFORMED;
                    }
                }
                pos += 5U;
            } else {
                return ParseStatus::JSON_MALFORMED;
            }
            continue;
        }
        if (c == '"') {
            ++pos;
            return ParseStatus::JSON_OK;
        }
        ++pos;
    }
    return ParseStatus::JSON_MALFORMED;
}

JsonParser::ParseStatus JsonParser::skipNumber(const char* s, size_t len, size_t& pos) {
    const size_t start = pos;
    if (pos < len && s[pos] == '-') {
        ++pos;
    }
    if (pos >= len || !isdigit(static_cast<unsigned char>(s[pos]))) {
        return ParseStatus::JSON_MALFORMED;
    }
    if (s[pos] == '0') {
        ++pos;
        if (pos < len && isdigit(static_cast<unsigned char>(s[pos]))) {
            return ParseStatus::JSON_MALFORMED;  // Leading zero prohibited by RFC 8259
        }
    } else {
        while (pos < len && isdigit(static_cast<unsigned char>(s[pos]))) {
            ++pos;
        }
    }
    if (pos < len && s[pos] == '.') {
        ++pos;
        if (pos >= len || !isdigit(static_cast<unsigned char>(s[pos]))) {
            return ParseStatus::JSON_MALFORMED;
        }
        while (pos < len && isdigit(static_cast<unsigned char>(s[pos]))) {
            ++pos;
        }
    }
    if (pos < len && (s[pos] == 'e' || s[pos] == 'E')) {
        ++pos;
        if (pos < len && (s[pos] == '+' || s[pos] == '-')) {
            ++pos;
        }
        if (pos >= len || !isdigit(static_cast<unsigned char>(s[pos]))) {
            return ParseStatus::JSON_MALFORMED;
        }
        while (pos < len && isdigit(static_cast<unsigned char>(s[pos]))) {
            ++pos;
        }
    }
    // Check finite float conversion
    char tmp[48];
    const size_t n = pos - start;
    if (n >= sizeof(tmp)) {
        return ParseStatus::JSON_NON_FINITE_NUMBER;
    }
    memcpy(tmp, s + start, n);
    tmp[n]          = '\0';
    const double dv = strtod(tmp, nullptr);
    if (!isfinite(dv)) {
        return ParseStatus::JSON_NON_FINITE_NUMBER;
    }
    return ParseStatus::JSON_OK;
}

JsonParser::ParseStatus JsonParser::validateValue(const char* s, size_t len, size_t& pos,
                                                  uint8_t depth) {
    if (depth > 6U) {
        return ParseStatus::JSON_DEPTH_EXCEEDED;
    }
    skipWs(s, len, pos);
    if (pos >= len) {
        return ParseStatus::JSON_MALFORMED;
    }
    const char c = s[pos];
    if (c == '"') {
        return skipString(s, len, pos);
    }
    if (c == '{') {
        ++pos;
        skipWs(s, len, pos);
        if (pos < len && s[pos] == '}') {
            ++pos;
            return ParseStatus::JSON_OK;
        }
        while (pos < len) {
            skipWs(s, len, pos);
            ParseStatus st = skipString(s, len, pos);
            if (st != ParseStatus::JSON_OK) {
                return st;
            }
            skipWs(s, len, pos);
            if (pos >= len || s[pos] != ':') {
                return ParseStatus::JSON_MALFORMED;
            }
            ++pos;
            st = validateValue(s, len, pos, static_cast<uint8_t>(depth + 1U));
            if (st != ParseStatus::JSON_OK) {
                return st;
            }
            skipWs(s, len, pos);
            if (pos < len && s[pos] == ',') {
                ++pos;
                continue;
            }
            if (pos < len && s[pos] == '}') {
                ++pos;
                return ParseStatus::JSON_OK;
            }
            return ParseStatus::JSON_MALFORMED;
        }
        return ParseStatus::JSON_MALFORMED;
    }
    if (c == '[') {
        ++pos;
        skipWs(s, len, pos);
        if (pos < len && s[pos] == ']') {
            ++pos;
            return ParseStatus::JSON_OK;
        }
        while (pos < len) {
            const ParseStatus st = validateValue(s, len, pos, static_cast<uint8_t>(depth + 1U));
            if (st != ParseStatus::JSON_OK) {
                return st;
            }
            skipWs(s, len, pos);
            if (pos < len && s[pos] == ',') {
                ++pos;
                continue;
            }
            if (pos < len && s[pos] == ']') {
                ++pos;
                return ParseStatus::JSON_OK;
            }
            return ParseStatus::JSON_MALFORMED;
        }
        return ParseStatus::JSON_MALFORMED;
    }
    if (c == '-' || isdigit(static_cast<unsigned char>(c))) {
        return skipNumber(s, len, pos);
    }
    if (pos + 4U <= len && memcmp(s + pos, "true", 4U) == 0) {
        pos += 4U;
        return ParseStatus::JSON_OK;
    }
    if (pos + 5U <= len && memcmp(s + pos, "false", 5U) == 0) {
        pos += 5U;
        return ParseStatus::JSON_OK;
    }
    if (pos + 4U <= len && memcmp(s + pos, "null", 4U) == 0) {
        pos += 4U;
        return ParseStatus::JSON_OK;
    }
    if ((pos + 3U <= len && memcmp(s + pos, "NaN", 3U) == 0) ||
        (pos + 8U <= len && memcmp(s + pos, "Infinity", 8U) == 0)) {
        return ParseStatus::JSON_NON_FINITE_NUMBER;
    }
    return ParseStatus::JSON_MALFORMED;
}

JsonParser::ParseStatus JsonParser::validateObject(const char* json, size_t len) {
    if (json == nullptr || len == 0U) {
        return ParseStatus::JSON_EMPTY;
    }
    size_t pos = 0U;
    skipWs(json, len, pos);
    if (pos >= len) {
        return ParseStatus::JSON_EMPTY;
    }
    if (json[pos] != '{') {
        return ParseStatus::JSON_MALFORMED;
    }
    const ParseStatus st = validateValue(json, len, pos, 0U);
    if (st != ParseStatus::JSON_OK) {
        return st;
    }
    skipWs(json, len, pos);
    return (pos == len) ? ParseStatus::JSON_OK : ParseStatus::JSON_MALFORMED;
}

JsonParser::ParseStatus JsonParser::findKeyValueSpan(const char* json, size_t len, const char* key,
                                                     size_t& outStart, size_t& outEnd) {
    if (json == nullptr || key == nullptr) {
        return ParseStatus::JSON_MALFORMED;
    }
    const size_t keyLen = strlen(key);
    size_t pos          = 0U;
    skipWs(json, len, pos);
    if (pos >= len || json[pos] != '{') {
        return ParseStatus::JSON_MALFORMED;
    }
    ++pos;
    skipWs(json, len, pos);
    if (pos < len && json[pos] == '}') {
        return ParseStatus::JSON_NOT_FOUND;
    }

    while (pos < len) {
        skipWs(json, len, pos);
        const size_t kStart = pos;
        if (skipString(json, len, pos) != ParseStatus::JSON_OK) {
            return ParseStatus::JSON_MALFORMED;
        }
        const size_t kEnd = pos;
        const bool match  = ((kEnd - kStart) == (keyLen + 2U) &&
                            memcmp(json + kStart + 1U, key, keyLen) == 0);

        skipWs(json, len, pos);
        if (pos >= len || json[pos] != ':') {
            return ParseStatus::JSON_MALFORMED;
        }
        ++pos;
        skipWs(json, len, pos);
        const size_t vStart  = pos;
        const ParseStatus st = validateValue(json, len, pos, 1U);
        if (st != ParseStatus::JSON_OK) {
            return st;
        }
        const size_t vEnd = pos;
        if (match) {
            outStart = vStart;
            outEnd   = vEnd;
            return ParseStatus::JSON_OK;
        }
        skipWs(json, len, pos);
        if (pos < len && json[pos] == ',') {
            ++pos;
            continue;
        }
        if (pos < len && json[pos] == '}') {
            return ParseStatus::JSON_NOT_FOUND;
        }
        return ParseStatus::JSON_MALFORMED;
    }
    return ParseStatus::JSON_NOT_FOUND;
}

bool JsonParser::hasKey(const char* json, size_t len, const char* key) {
    size_t s = 0U, e = 0U;
    return findKeyValueSpan(json, len, key, s, e) == ParseStatus::JSON_OK;
}

JsonParser::ParseStatus JsonParser::getString(const char* json, size_t len, const char* key,
                                              char* outBuf, size_t maxLen) {
    if (outBuf == nullptr || maxLen == 0U) {
        return ParseStatus::JSON_MALFORMED;
    }
    size_t s = 0U, e = 0U;
    const ParseStatus st = findKeyValueSpan(json, len, key, s, e);
    if (st != ParseStatus::JSON_OK) {
        return st;
    }
    if (e < s + 2U || json[s] != '"' || json[e - 1U] != '"') {
        return ParseStatus::JSON_TYPE_MISMATCH;
    }
    size_t outPos = 0U;
    for (size_t i = s + 1U; i + 1U < e; ++i) {
        if (outPos + 1U >= maxLen) {
            outBuf[outPos] = '\0';
            return ParseStatus::JSON_TYPE_MISMATCH;  // Oversized string
        }
        char c = json[i];
        if (c == '\\' && i + 2U < e) {
            ++i;
            switch (json[i]) {
                case '"':
                    c = '"';
                    break;
                case '\\':
                    c = '\\';
                    break;
                case '/':
                    c = '/';
                    break;
                case 'n':
                    c = '\n';
                    break;
                case 'r':
                    c = '\r';
                    break;
                case 't':
                    c = '\t';
                    break;
                default:
                    c = json[i];
                    break;
            }
        }
        outBuf[outPos++] = c;
    }
    outBuf[outPos] = '\0';
    return ParseStatus::JSON_OK;
}

JsonParser::ParseStatus JsonParser::getInt(const char* json, size_t len, const char* key,
                                           int32_t& outVal) {
    size_t s = 0U, e = 0U;
    const ParseStatus st = findKeyValueSpan(json, len, key, s, e);
    if (st != ParseStatus::JSON_OK) {
        return st;
    }
    if (s >= e || (!isdigit(static_cast<unsigned char>(json[s])) && json[s] != '-')) {
        return ParseStatus::JSON_TYPE_MISMATCH;
    }
    char tmp[32];
    const size_t n = e - s;
    if (n >= sizeof(tmp)) {
        return ParseStatus::JSON_TYPE_MISMATCH;
    }
    memcpy(tmp, json + s, n);
    tmp[n] = '\0';
    // Reject floats where integer expected
    if (strchr(tmp, '.') != nullptr || strchr(tmp, 'e') != nullptr ||
        strchr(tmp, 'E') != nullptr) {
        return ParseStatus::JSON_TYPE_MISMATCH;
    }
    char* endPtr    = nullptr;
    const long val  = strtol(tmp, &endPtr, 10);
    if (endPtr == tmp || *endPtr != '\0') {
        return ParseStatus::JSON_TYPE_MISMATCH;
    }
    outVal = static_cast<int32_t>(val);
    return ParseStatus::JSON_OK;
}

JsonParser::ParseStatus JsonParser::getUInt(const char* json, size_t len, const char* key,
                                            uint32_t& outVal) {
    int32_t iv = 0;
    const ParseStatus st = getInt(json, len, key, iv);
    if (st != ParseStatus::JSON_OK) {
        return st;
    }
    if (iv < 0) {
        return ParseStatus::JSON_TYPE_MISMATCH;
    }
    outVal = static_cast<uint32_t>(iv);
    return ParseStatus::JSON_OK;
}

JsonParser::ParseStatus JsonParser::getFloat(const char* json, size_t len, const char* key,
                                             float& outVal) {
    size_t s = 0U, e = 0U;
    const ParseStatus st = findKeyValueSpan(json, len, key, s, e);
    if (st != ParseStatus::JSON_OK) {
        return st;
    }
    if (s >= e || (!isdigit(static_cast<unsigned char>(json[s])) && json[s] != '-')) {
        return ParseStatus::JSON_TYPE_MISMATCH;
    }
    char tmp[40];
    const size_t n = e - s;
    if (n >= sizeof(tmp)) {
        return ParseStatus::JSON_TYPE_MISMATCH;
    }
    memcpy(tmp, json + s, n);
    tmp[n]          = '\0';
    char* endPtr    = nullptr;
    const double dv = strtod(tmp, &endPtr);
    if (endPtr == tmp || *endPtr != '\0' || !isfinite(dv)) {
        return ParseStatus::JSON_NON_FINITE_NUMBER;
    }
    outVal = static_cast<float>(dv);
    return ParseStatus::JSON_OK;
}

JsonParser::ParseStatus JsonParser::getBool(const char* json, size_t len, const char* key,
                                            bool& outVal) {
    size_t s = 0U, e = 0U;
    const ParseStatus st = findKeyValueSpan(json, len, key, s, e);
    if (st != ParseStatus::JSON_OK) {
        return st;
    }
    const size_t n = e - s;
    if (n == 4U && memcmp(json + s, "true", 4U) == 0) {
        outVal = true;
        return ParseStatus::JSON_OK;
    }
    if (n == 5U && memcmp(json + s, "false", 5U) == 0) {
        outVal = false;
        return ParseStatus::JSON_OK;
    }
    return ParseStatus::JSON_TYPE_MISMATCH;
}

JsonParser::ParseStatus JsonParser::getStringArray(const char* json, size_t len, const char* key,
                                                   char outItems[][32], size_t maxItems,
                                                   size_t& outCount) {
    outCount = 0U;
    size_t s = 0U, e = 0U;
    const ParseStatus st = findKeyValueSpan(json, len, key, s, e);
    if (st != ParseStatus::JSON_OK) {
        return st;
    }
    if (e < s + 2U || json[s] != '[' || json[e - 1U] != ']') {
        return ParseStatus::JSON_TYPE_MISMATCH;
    }
    size_t pos = s + 1U;
    skipWs(json, e - 1U, pos);
    while (pos < e - 1U && outCount < maxItems) {
        skipWs(json, e - 1U, pos);
        if (json[pos] != '"') {
            return ParseStatus::JSON_TYPE_MISMATCH;
        }
        const size_t strStart = pos;
        if (skipString(json, e, pos) != ParseStatus::JSON_OK) {
            return ParseStatus::JSON_MALFORMED;
        }
        const size_t strLen = (pos - strStart) - 2U;
        const size_t cp     = (strLen < 31U) ? strLen : 31U;
        memcpy(outItems[outCount], json + strStart + 1U, cp);
        outItems[outCount][cp] = '\0';
        ++outCount;
        skipWs(json, e - 1U, pos);
        if (pos < e - 1U && json[pos] == ',') {
            ++pos;
        }
    }
    return ParseStatus::JSON_OK;
}

}  // namespace api
}  // namespace tankview
